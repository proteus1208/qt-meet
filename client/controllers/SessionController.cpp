#include "SessionController.h"
#include <QRegularExpression>
#include "common/ChatSpaceModel.h"

#include <QFutureWatcher>
#include <QJsonDocument>
#include <QImageReader>
#include <QBuffer>
#include <QUrlQuery>
#include <QUuid>
#include <QUrl>
#include <QTimer>
#include <QCoreApplication>
#include <QEvent>
#include <QSettings>
#include <utility>

#include "common/EnvelopeFactory.h"
#include "common/Logger.h"
#include "core/NetworkClient.h"

namespace qm {

SessionController::SessionController(NetworkClient *network, QObject *parent)
    : QObject(parent)
    , m_network(network)
{
    m_idle.setSingleShot(true);
    connect(&m_idle,&QTimer::timeout,this,&SessionController::lock);
    connect(this,&SessionController::lockChanged,this,&SessionController::publishChatFocus);
    m_presenceHeartbeat=new QTimer(this);
    m_presenceHeartbeat->setInterval(25000);
    connect(m_presenceHeartbeat,&QTimer::timeout,this,&SessionController::publishChatFocus);
    connect(this,&SessionController::sessionChanged,this,&SessionController::publishChatFocus);
    connect(m_network,&NetworkClient::envelopeReceived,this,[this](const proto::Envelope &e) {
        if (!m_loggedIn || !e.has_account_changed()) return;
        if (m_accountBusy) m_refreshAccount=true;
        else accountAction({});
    });
    connect(&m_retry, &RetryCountdown::changed, this, &SessionController::retryChanged);
    connect(&m_retry, &RetryCountdown::elapsed, this, &SessionController::dial);
    connect(m_network, &NetworkClient::stateChanged, this, [this](NetworkClient::State state) {
        Q_EMIT connectedChanged();
        if (state == NetworkClient::State::Connected && m_onConnected) {
            auto request = std::exchange(m_onConnected, {});
            request();
        } else if (state == NetworkClient::State::Disconnected) {
            if (m_loggedIn) {
                m_error = tr("Connection lost. Check the server and sign in again.");
                if (m_reconnect && prepareSaved()) {
                    m_error = tr("Connection lost.");
                    m_retry.schedule();
                }
                clearSession();
                Q_EMIT errorChanged();
            } else if (m_busy) {
                failLogin(tr("Connection closed. Check the server address and port."), true);
            }
        }
    });
    connect(m_network, &NetworkClient::errorOccurred, this, [this](const QString &msg) {
        if (m_busy)
            failLogin(msg, true);
    });
}

void SessionController::setIdleMinutes(int minutes)
{
    if (!m_loggedIn || m_locked) return;
    m_idleMinutes=qBound(0,minutes,1440);
    QSettings().setValue(m_lockKey+"/minutes",m_idleMinutes);
    Q_EMIT idleChanged();
    resetIdle();
}

void SessionController::resetIdle()
{
    m_idle.stop();
    if (!m_loggedIn || m_locked || !m_idleMinutes) {
        QCoreApplication::instance()->removeEventFilter(this);
        return;
    }
    QCoreApplication::instance()->installEventFilter(this);
    m_idle.start(m_idleMinutes*60000);
}

bool SessionController::eventFilter(QObject *,QEvent *event)
{
    if (m_loggedIn && !m_locked && m_idleMinutes && event->spontaneous()) {
        switch (event->type()) {
        case QEvent::KeyPress: case QEvent::MouseButtonPress: case QEvent::MouseMove:
        case QEvent::TouchBegin: case QEvent::TouchUpdate: case QEvent::Wheel:
            m_idle.start(); break;
        default: break;
        }
    }
    return false;
}

void SessionController::lock()
{
    if (m_loggedIn && !m_locked) {
        m_locked=true;
        QSettings().setValue(m_lockKey+"/locked",true);
        resetIdle();
        Q_EMIT lockChanged();
    }
}

void SessionController::unlock(const QString &password)
{
    if (!m_locked || !m_loggedIn || m_unlocking || password.isEmpty()) return;
    auto env=EnvelopeFactory::request();
    env.mutable_account_request()->set_action(proto::AccountRequest::UNLOCK);
    env.mutable_account_request()->set_unlock_password(password.toStdString());
    auto *watcher=new QFutureWatcher<proto::Envelope>(this);
    m_unlocking=true;
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,epoch=m_accountSession] {
        watcher->deleteLater();
        if (m_accountSession!=epoch) return;
        m_unlocking=false;
        QString reason=tr("Unlock failed. Check the connection and server version.");
        try {
            const auto reply=watcher->result();
            const auto &result=reply.account_result();
            if (!result.error().empty()) reason=QString::fromStdString(result.error());
            else if (result.state_json()==R"({"unlocked":true})") {
                QSettings().remove(m_lockKey+"/locked");
                m_locked=false;
                resetIdle();
                Q_EMIT lockChanged();
                return;
            }
        } catch (const std::exception &) {}
        Q_EMIT unlockFailed(reason);
    });
    watcher->setFuture(m_network->request(env,10000));
}

void SessionController::chatViewDestroyed(QObject *source)
{
    if (m_focusedChats.remove(source) && m_focusedChats.isEmpty()) publishChatFocus();
}

void SessionController::setChatFocused(QObject *source,bool active)
{
    if (!source || m_focusedChats.contains(source)==active) return;
    if (!active) { chatViewDestroyed(source); return; }
    if (source!=this) connect(source,&QObject::destroyed,this,&SessionController::chatViewDestroyed,Qt::UniqueConnection);
    m_focusedChats.insert(source);
    if (m_focusedChats.size()==1) publishChatFocus();
}

void SessionController::publishChatFocus()
{
    const bool active=!m_locked && !m_focusedChats.isEmpty();
    if (!active || !m_loggedIn) m_presenceHeartbeat->stop();
    if (!m_loggedIn) return;
    if (active && !m_presenceHeartbeat->isActive()) m_presenceHeartbeat->start();
    auto e=EnvelopeFactory::event();
    e.mutable_presence_evt()->set_presence(active ? proto::PRESENCE_ONLINE : proto::PRESENCE_OFFLINE);
    m_network->post(e);
}

bool SessionController::loggedIn() const
{
    return m_loggedIn;
}

bool SessionController::busy() const
{
    return m_busy;
}

UserId SessionController::userId() const
{
    return m_me.id();
}

qint64 SessionController::userIdForQml() const
{
    return qint64(m_me.id());
}

QString SessionController::displayName() const
{
    return QString::fromStdString(m_me.display_name());
}

QString SessionController::serverHost() const
{
    return m_serverHost;
}

void SessionController::setServerHost(const QString &host)
{
    if (m_serverHost == host)
        return;
    if (m_busy || retrySeconds()) cancelLogin();
    m_serverHost = host;
    Q_EMIT serverHostChanged();
}

int SessionController::serverPort() const
{
    return int(m_serverPort);
}

void SessionController::setServerPort(int port)
{
    if (m_serverPort == quint16(port))
        return;
    if (m_busy || retrySeconds()) cancelLogin();
    m_serverPort = quint16(port);
    Q_EMIT serverHostChanged();
}

bool SessionController::connected() const
{
    return m_network && m_network->state() == NetworkClient::State::Connected;
}

QString SessionController::errorString() const
{
    return m_error;
}

QString SessionController::sessionToken() const
{
    return m_token;
}

QString SessionController::httpBaseUrl() const
{
    return m_httpBaseUrl;
}

quint16 SessionController::rtcPortMin() const
{
    return m_rtcPortMin;
}

quint16 SessionController::rtcPortMax() const
{
    return m_rtcPortMax;
}

int SessionController::transportMode() const
{
    return m_transportMode;
}

QString SessionController::transportModeLabel() const
{
    return m_transportMode == 1 ? tr("Automatic LAN delivery") : tr("WebRTC");
}

int SessionController::defaultCallBitrateKbps() const
{
    return m_defaultCallBitrateKbps;
}

int SessionController::defaultMeetingBitrateKbps() const
{
    return m_defaultMeetingBitrateKbps;
}

void SessionController::restoreLogin(const QString &profile)
{
    m_store.setProfile(profile);
    if (!m_store.load(m_saved))
        storageFailure(tr("Saved sign-in is unavailable. Enter your password again."));
    m_saved.password.clear();
    if (!m_saved.username.isEmpty()) {
        setServerHost(m_saved.host);
        setServerPort(m_saved.port);
    }
    Q_EMIT savedLoginChanged();
}

void SessionController::storageFailure(const QString &message)
{
    m_error = message;
    Q_EMIT errorChanged();
    Q_EMIT storageError(message);
}

bool SessionController::forgetLogin()
{
    if (retrySeconds()) cancelLogin();
    if (!m_store.remove()) {
        storageFailure(tr("Could not remove the saved sign-in."));
        return false;
    }
    m_saved = {};
    m_reconnect = false;
    Q_EMIT savedLoginChanged();
    return true;
}

bool SessionController::changeAutoLogin(bool enabled)
{
    if (retrySeconds()) cancelLogin();
    if (m_saved.username.isEmpty() || enabled == m_saved.automatic) return true;
    LoginRecord record;
    if (!m_store.load(record) || record.username != m_saved.username || record.host != m_saved.host
        || record.port != m_saved.port || record.certificate != m_saved.certificate) {
        storageFailure(tr("Saved sign-in has changed. Enter your password again."));
        return false;
    }
    record.automatic = enabled;
    if (!m_store.save(record)) {
        storageFailure(tr("Could not update automatic sign-in."));
        return false;
    }
    m_saved.automatic = enabled;
    Q_EMIT savedLoginChanged();
    return true;
}

bool SessionController::prepareSaved()
{
    LoginRecord record;
    if (!m_store.load(record) || !record.valid() || record.host != m_serverHost
        || record.port != m_serverPort || record.username != m_saved.username
        || record.certificate != m_saved.certificate || record.automatic != m_saved.automatic) {
        storageFailure(tr("Saved sign-in is unavailable for this server. Enter your password again."));
        return false;
    }
    m_pending = std::move(record);
    m_registering = false;
    m_remember = true;
    m_usingSaved = true;
    return true;
}

void SessionController::startAutoLogin()
{
    if (m_autoStarted) return;
    m_autoStarted = true;
    if (autoLogin() && !m_busy && !m_loggedIn && prepareSaved()) dial();
}

void SessionController::signIn(const QString &username, const QString &password,
                               bool remember, bool automatic, bool useSaved)
{
    if (m_busy || m_loggedIn) return;
    m_retry.reset();
    m_pending = {};
    m_registering = false;
    m_usingSaved = false;
    m_remember = remember && canRemember();
    if (useSaved) {
        if (username.trimmed() != m_saved.username || !password.isEmpty() || !m_remember) {
            failLogin(tr("Enter your password for this account."));
            return;
        }
        if (!prepareSaved()) return;
    } else {
        m_pending = {m_serverHost.trimmed(), m_serverPort, username.trimmed(), password, {},
                     m_remember && automatic};
    }
    dial();
}

void SessionController::login(const QString &username, const QString &password)
{
    signIn(username, password, false, false, false);
}

void SessionController::registerUser(const QString &username, const QString &displayName,
                                     const QString &password, const QString &birthday, const QString &organization)
{
    if (m_busy || m_loggedIn) return;
    m_retry.reset();
    m_birthday=birthday.trimmed();
    m_organization=organization.simplified();
    m_registering = true;
    m_registrationName = displayName;
    m_usingSaved = m_remember = false;
    m_pending = {m_serverHost.trimmed(), m_serverPort, username.trimmed(), password, {}, false};
    dial();
}

void SessionController::logout()
{
    if (!m_loggedIn) {
        cancelLogin();
        return;
    }
    m_retry.reset();
    proto::Envelope env = EnvelopeFactory::request();
    env.mutable_logout();
    m_network->post(env);
    clearSession();
    m_network->disconnectFromServer();
}

QUrl SessionController::noticeUrl(const QString &asset) const
{
    static const QRegularExpression valid("^[a-f0-9-]{36}[.](png|bin)$");
    if (!m_loggedIn || !valid.match(asset).hasMatch()) return {};
    QUrl url(m_httpBaseUrl);
    url.setPath("/notices/"+asset);
    QUrlQuery query;
    query.addQueryItem("t",m_token);
    url.setQuery(query);
    return url;
}

QUrl SessionController::collectibleUrl(const QString &asset) const
{
    if (!m_loggedIn || asset.isEmpty() || asset.contains('/') || asset.contains("..")) return {};
    QUrl url(m_httpBaseUrl);
    url.setPath("/collectibles/"+asset);
    QUrlQuery query;
    query.addQueryItem("t",m_token);
    url.setQuery(query);
    return url;
}

void SessionController::requestGifts(qint64 peer)
{
    if (!m_loggedIn || peer<=0) return;
    auto e=EnvelopeFactory::request();
    auto *r=e.mutable_account_request();
    r->set_action(proto::AccountRequest::GIFT_PROFILE);
    r->set_recipient(peer);
    auto *watcher=new QFutureWatcher<proto::Envelope>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,peer,session=m_accountSession] {
        watcher->deleteLater();
        if (!m_loggedIn || m_accountSession!=session) return;
        QVariantMap data;
        try {
            const auto res=watcher->result().account_result();
            if (res.error().empty())
                data=QJsonDocument::fromJson(QByteArray::fromStdString(res.state_json())).toVariant().toMap();
        } catch (const std::exception &) {}
        Q_EMIT distinctionsReady(peer,data["awards"].toList(),data["level"].toMap());
        Q_EMIT giftsReady(peer,data["items"].toList(),data["receipts"].toList());
    });
    watcher->setFuture(m_network->request(e));
}

QVariantMap SessionController::portrait(qint64 peer,qint64 version)
{
    if (!m_loggedIn || peer<=0 || version<=0) return {};
    const auto key=QString::number(peer)+"/"+QString::number(version);
    if (auto *cached=m_portraits.object(key)) return *cached;
    if (m_loadingPortraits.contains(key)) return {};
    m_loadingPortraits.insert(key);
    auto envelope=EnvelopeFactory::request();
    auto *req=envelope.mutable_account_request();
    req->set_action(proto::AccountRequest::STATUS);
    req->set_recipient(peer);
    auto *watcher=new QFutureWatcher<proto::Envelope>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,peer,version,key,session=m_accountSession] {
        watcher->deleteLater();
        if (session!=m_accountSession || !m_loggedIn) return;
        m_loadingPortraits.remove(key);
        try {
            const auto reply=watcher->result();
            const auto data=QJsonDocument::fromJson(QByteArray::fromStdString(reply.account_result().state_json())).toVariant().toMap();
            if (!data.contains("picture")) return;
            m_portraits.insert(key,new QVariantMap(data));
            Q_EMIT portraitReady(peer,version,data);
        } catch (const std::exception &) {
            // Leave initials visible. A later view can retry this portrait.
        }
    });
    watcher->setFuture(m_network->request(envelope));
    return {};
}

void SessionController::accountAction(const QVariantMap &request)
{
    if (!m_loggedIn || m_accountBusy) return;
    proto::AccountRequest::Action op=proto::AccountRequest::STATUS;
    if (!proto::AccountRequest::Action_Parse(request.value("op","STATUS").toString().toStdString(),&op)) return;
    auto e=EnvelopeFactory::request();
    auto *r=e.mutable_account_request();
    r->set_action(op);
    r->set_item(request.value("item").toLongLong());
    r->set_seller(request.value("seller").toLongLong());
    if (op==proto::AccountRequest::GIFT_PROFILE) return;
    if (op==proto::AccountRequest::COLLECTION)
        r->set_collection_json(QJsonDocument::fromVariant(request.value("collection")).toJson(QJsonDocument::Compact).toStdString());
    if (op==proto::AccountRequest::OVERLAY) {
        r->set_overlay_id(request.value("preset").toUInt());
        r->set_overlay_scale(request.value("scale",1.2).toFloat());
        r->set_overlay_x(request.value("x").toFloat());
        r->set_overlay_y(request.value("y").toFloat());
        const auto url=request.value("source").toUrl();
        if (r->overlay_id()==12 && !url.isEmpty()) {
            QImageReader reader(url.toLocalFile());
            reader.setAutoTransform(true);
            const auto size=reader.size();
            QImage image;
            if (url.isLocalFile() && !size.isEmpty() && qint64(size.width())*size.height()<=64000000)
                image=reader.read();
            if (image.width()>256 || image.height()>256)
                image=image.scaled(256,256,Qt::KeepAspectRatio,Qt::SmoothTransformation);
            QBuffer png;
            png.open(QIODevice::WriteOnly);
            if (image.isNull() || !image.convertToFormat(QImage::Format_ARGB32).save(&png,"PNG") || png.size()>290000) {
                Q_EMIT accountResult(tr("Choose a readable frame image under 64 megapixels."),true);
                return;
            }
            r->set_photo(png.data().toStdString());
        }
    }
    if (op==proto::AccountRequest::AVATAR) {
        proto::SpaceRequest image;
        if (!prepareSpacePhoto(&image,request.value("source").toUrl(),request.value("zoom",1).toDouble(),
                               request.value("x",0.5).toDouble(),request.value("y",0.5).toDouble())) {
            Q_EMIT accountResult(tr("Choose a readable image under 64 megapixels."),true);
            return;
        }
        r->set_photo(image.photo());
    }
    if (op==proto::AccountRequest::SEND_CREDITS && request.contains("hundredths"))
        r->set_amount_hundredths(request.value("hundredths").toLongLong());
    else r->set_amount(request.value("amount").toLongLong());
    r->set_recipient(request.value("recipient").toULongLong());
    r->set_price(request.value("price").toLongLong());
    r->set_quantity(request.value("quantity").toInt());
    // Avatar source URLs are validated by prepareSpacePhoto above. Preserve
    // all pixels of bundled emoji even when an older view omits the flag.
    r->set_enabled(op==proto::AccountRequest::AVATAR
                   ? request.value("source").toUrl().scheme()=="image"
                   : request.value("enabled").toBool());
    r->set_badge(request.value("badge").toString().toStdString());
    r->set_request_id(QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString());
    m_accountBusy=true;
    Q_EMIT accountChanged();
    auto *watcher=new QFutureWatcher<proto::Envelope>(this);
    connect(watcher,&QFutureWatcherBase::finished,this,[this,watcher,op,session=m_accountSession] {
        watcher->deleteLater();
        if (!m_loggedIn || m_accountSession!=session) return;
        QString error;
        try {
            const auto reply=watcher->result();
            const auto &res=reply.account_result();
            auto data=QJsonDocument::fromJson(QByteArray::fromStdString(res.state_json())).toVariant().toMap();
            if (!res.error().empty()) error=QString::fromStdString(res.error());
            else if (!data.isEmpty()) m_account=data;
            else error=tr("Account unavailable. Check the server version.");
        } catch (const std::exception &) { error=tr("Connection lost. Refresh to check your balance."); }
        m_accountBusy=false;
        Q_EMIT accountChanged();
        if (!error.isEmpty() || op!=proto::AccountRequest::STATUS)
            Q_EMIT accountResult(error.isEmpty() ? (op==proto::AccountRequest::GIFT ? tr("Gift sent.") : op==proto::AccountRequest::SEND_CREDITS ? tr("Credits sent.") : tr("Account updated.")) : error,!error.isEmpty());
        if (std::exchange(m_refreshAccount,false)) accountAction({});
    });
    watcher->setFuture(m_network->request(e));
}

void SessionController::clearSession()
{
    m_reconnect = false;
    m_loggedIn = false;
    m_idle.stop();
    m_unlocking=false;
    if (m_locked) { m_locked=false; Q_EMIT lockChanged(); }
    ++m_accountSession;
    m_account.clear();
    m_portraits.clear();
    m_loadingPortraits.clear();
    m_accountBusy=m_refreshAccount=false;
    Q_EMIT accountChanged();
    m_token.clear();
    m_httpBaseUrl.clear();
    m_me.Clear();
    Q_EMIT sessionChanged();
}

void SessionController::cancelLogin()
{
    if (m_loggedIn) return;
    ++m_attempt;
    m_onConnected = {};
    m_retry.reset();
    m_pending = {};
    m_error.clear();
    if (m_busy) {
        m_busy = false;
        m_network->disconnectFromServer();
        Q_EMIT busyChanged();
    }
    Q_EMIT errorChanged();
}

void SessionController::retryNow()
{
    if (!retrySeconds() || m_loggedIn || m_busy) return;
    m_retry.skip();
    dial();
}

void SessionController::failLogin(const QString &reason, bool transient)
{
    ++m_attempt;
    m_onConnected = {};
    m_busy = false;
    m_error = reason;
    m_network->disconnectFromServer();
    if (transient && !m_registering && !m_pending.password.isEmpty()) {
        m_retry.schedule();
    } else {
        m_pending = {};
        m_retry.reset();
    }
    Q_EMIT busyChanged();
    Q_EMIT errorChanged();
    Q_EMIT loginFailed(m_error);
}

void SessionController::dial()
{
    if (m_busy || m_loggedIn) return;
    if (m_pending.host.isEmpty() || !m_pending.port || m_pending.username.isEmpty()
        || m_pending.password.isEmpty()) {
        failLogin(tr("Enter a server, port, username and password."));
        return;
    }

    m_busy = true;
    m_error.clear();
    Q_EMIT busyChanged();
    Q_EMIT errorChanged();

    const auto attempt = ++m_attempt;
    m_onConnected = [this, attempt] {
        const auto cert = m_network->peerCertificateDigest();
        if (cert.isEmpty() || (!m_pending.certificate.isEmpty() && m_pending.certificate != cert)) {
            failLogin(tr("The server certificate changed. Verify the server before entering your password again."));
            return;
        }
        m_pending.certificate = cert;
        proto::Envelope env = EnvelopeFactory::request();
        auto *req = env.mutable_login_req();
        req->set_username(m_pending.username.toStdString());
        req->set_password(m_pending.password.toStdString());
        req->set_register_new(m_registering);
        if (m_registering) {
            req->set_display_name(m_registrationName.toStdString());
            req->set_birthday(m_birthday.toStdString());
            req->set_organization(m_organization.toStdString());
        }
        req->set_client_version("0.1.0");

        auto *watcher = new QFutureWatcher<proto::Envelope>(this);
        connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this, [this, watcher, attempt] {
            watcher->deleteLater();
            if (!m_busy || attempt != m_attempt) return;
            try {
                onLoginReply(watcher->result());
            } catch (const std::exception &ex) {
                failLogin(QString::fromUtf8(ex.what()), true);
            }
        });
        watcher->setFuture(m_network->request(env, 10000));
    };
    QTimer::singleShot(10000, this, [this, attempt] {
        if (attempt == m_attempt && m_onConnected)
            failLogin(tr("Connection timed out. Check the server address and port."), true);
    });
    m_network->connectToServer(m_pending.host, quint16(m_pending.port));
}

void SessionController::onLoginReply(const proto::Envelope &reply)
{
    if (!reply.has_login_res()) {
        failLogin(tr("Unexpected response from the server."));
        return;
    }

    const auto &res = reply.login_res();
    if (!res.ok()) {
        switch (res.error()) {
        case proto::ERR_FORBIDDEN: failLogin(tr("Access is restricted or awaiting approval. Contact your administrator.")); break;
        case proto::ERR_UNAUTHORIZED:
            if (m_usingSaved) forgetLogin();
            failLogin(tr("Incorrect username or password."));
            break;
        case proto::ERR_BUSY:
            failLogin(tr("The server is busy."), true);
            break;
        case proto::ERR_CONFLICT: failLogin(tr("That username is taken. Try another or sign in.")); break;
        case proto::ERR_INVALID: failLogin(tr("Enter a username and password.")); break;
        default: failLogin(tr("Sign-in failed. Please try again.")); break;
        }
        return;
    }

    m_retry.reset();
    const bool saveFailed = m_remember && !m_usingSaved && !m_store.save(m_pending);
    m_reconnect = m_remember && !saveFailed && m_pending.automatic;
    if (m_remember && !saveFailed) {
        m_saved = m_pending;
        m_saved.password.clear();
        Q_EMIT savedLoginChanged();
    }
    m_pending = {};
    m_busy = false;
    Q_EMIT busyChanged();
    m_me = res.me();
    m_token = QString::fromStdString(res.session_token());
    m_httpBaseUrl = QString::fromStdString(res.http_base_url());
    if (res.rtc_port_min() > 0)
        m_rtcPortMin = quint16(res.rtc_port_min());
    if (res.rtc_port_max() > 0)
        m_rtcPortMax = quint16(res.rtc_port_max());
    m_transportMode = (res.transport_mode() == proto::TRANSPORT_MULTICAST) ? 1 : 0;
    if (res.default_call_bitrate_kbps() > 0)
        m_defaultCallBitrateKbps = int(res.default_call_bitrate_kbps());
    if (res.default_meeting_bitrate_kbps() > 0)
        m_defaultMeetingBitrateKbps = int(res.default_meeting_bitrate_kbps());
    // Server may advertise 127.0.0.1 when bound to Any; rewrite to the host we dialed.
    // Empty http_base_url means the server's HTTP media listener is down — leave it empty.
    if (!m_httpBaseUrl.isEmpty()) {
        QUrl http(m_httpBaseUrl);
        const QString host = http.host();
        if (host.isEmpty() || host == QLatin1String("127.0.0.1") || host == QLatin1String("localhost")
            || host == QLatin1String("::1")) {
            if (http.scheme().isEmpty())
                http.setScheme(QStringLiteral("http"));
            http.setHost(m_serverHost);
            if (http.port() <= 0)
                http.setPort(7401);
            m_httpBaseUrl = http.toString();
        }
    }
    for (int i = res.recent_chats_size() - 1; i >= 0; --i)
        Q_EMIT recentChat(res.recent_chats(i));
    m_loggedIn = true;
    m_lockKey="privacy/"+QString::fromLatin1((m_serverHost.toLower()+":"+QString::number(m_serverPort)+"/"+QString::number(userId())).toUtf8().toHex());
    m_idleMinutes=qBound(0,QSettings().value(m_lockKey+"/minutes",0).toInt(),1440);
    m_locked=m_usingSaved && (m_idleMinutes || QSettings().value(m_lockKey+"/locked").toBool());
    if (!m_locked) QSettings().remove(m_lockKey+"/locked");
    Q_EMIT idleChanged();
    Q_EMIT lockChanged();
    resetIdle();
    m_error.clear();
    Q_EMIT errorChanged();
    Q_EMIT sessionChanged();
    accountAction({});
    if (saveFailed) Q_EMIT storageError(tr("Signed in, but this device could not save the login."));
    qCInfo(lcApp) << "Logged in as" << displayName() << "id" << userId();
}

} // namespace qm
