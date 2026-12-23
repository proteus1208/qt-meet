#include "SessionController.h"

#include <QFutureWatcher>
#include <QUrl>
#include <QTimer>
#include <utility>

#include "common/EnvelopeFactory.h"
#include "common/Logger.h"
#include "core/NetworkClient.h"

namespace qm {

SessionController::SessionController(NetworkClient *network, QObject *parent)
    : QObject(parent)
    , m_network(network)
{
    connect(m_network, &NetworkClient::stateChanged, this, [this](NetworkClient::State state) {
        Q_EMIT connectedChanged();
        if (state == NetworkClient::State::Connected && m_onConnected) {
            auto request = std::exchange(m_onConnected, {});
            request();
        } else if (state == NetworkClient::State::Disconnected) {
            if (m_loggedIn) {
                m_error = tr("Connection lost. Check the server and sign in again.");
                clearSession();
                Q_EMIT errorChanged();
            } else if (m_busy) {
                failLogin(tr("Connection closed. Check the server address and port."));
            }
        }
    });
    connect(m_network, &NetworkClient::errorOccurred, this, [this](const QString &msg) {
        if (m_busy)
            failLogin(msg);
    });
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
    return m_transportMode == 1 ? QStringLiteral("Multicast") : QStringLiteral("Direct");
}

int SessionController::defaultCallBitrateKbps() const
{
    return m_defaultCallBitrateKbps;
}

int SessionController::defaultMeetingBitrateKbps() const
{
    return m_defaultMeetingBitrateKbps;
}

void SessionController::login(const QString &username, const QString &password)
{
    sendLogin(username, password, false, {});
}

void SessionController::registerUser(const QString &username, const QString &displayName,
                                     const QString &password)
{
    sendLogin(username, password, true, displayName);
}

void SessionController::logout()
{
    if (m_network && m_loggedIn) {
        proto::Envelope env = EnvelopeFactory::request();
        env.mutable_logout();
        m_network->post(env);
    }
    clearSession();
    m_network->disconnectFromServer();
}

void SessionController::clearSession()
{
    m_loggedIn = false;
    m_token.clear();
    m_httpBaseUrl.clear();
    m_me.Clear();
    Q_EMIT sessionChanged();
}

void SessionController::failLogin(const QString &reason)
{
    m_onConnected = {};
    m_busy = false;
    m_error = reason;
    m_network->disconnectFromServer();
    Q_EMIT busyChanged();
    Q_EMIT errorChanged();
    Q_EMIT loginFailed(m_error);
}

void SessionController::sendLogin(const QString &username, const QString &password, bool registerNew,
                                  const QString &displayName)
{
    if (m_busy || m_loggedIn)
        return;
    if (m_serverHost.trimmed().isEmpty() || !m_serverPort || username.trimmed().isEmpty()
        || password.isEmpty()) {
        failLogin(tr("Enter a server, port, username and password."));
        return;
    }

    m_busy = true;
    m_error.clear();
    Q_EMIT busyChanged();
    Q_EMIT errorChanged();

    // Each attempt dials the requested endpoint, including after changing servers.
    const auto attempt = ++m_attempt;
    m_onConnected = [this, attempt, username, password, registerNew, displayName] {
        proto::Envelope env = EnvelopeFactory::request();
        auto *req = env.mutable_login_req();
        req->set_username(username.trimmed().toStdString());
        req->set_password(password.toStdString());
        req->set_register_new(registerNew);
        req->set_display_name(displayName.toStdString());
        req->set_client_version("0.1.0");

        auto *watcher = new QFutureWatcher<proto::Envelope>(this);
        connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this, [this, watcher, attempt] {
            watcher->deleteLater();
            if (!m_busy || attempt != m_attempt)
                return;
            try {
                onLoginReply(watcher->result());
            } catch (const std::exception &ex) {
                failLogin(QString::fromUtf8(ex.what()));
            }
        });
        watcher->setFuture(m_network->request(env, 10000));
    };
    QTimer::singleShot(10000, this, [this, attempt] {
        if (attempt == m_attempt && m_onConnected)
            failLogin(tr("Connection timed out. Check the server address and port."));
    });
    m_network->connectToServer(m_serverHost.trimmed(), m_serverPort);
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
        case proto::ERR_UNAUTHORIZED: failLogin(tr("Incorrect username or password.")); break;
        case proto::ERR_CONFLICT: failLogin(tr("That username is taken. Try another or sign in.")); break;
        case proto::ERR_INVALID: failLogin(tr("Enter a username and password.")); break;
        default: failLogin(tr("Sign-in failed. Please try again.")); break;
        }
        return;
    }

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
    m_error.clear();
    Q_EMIT errorChanged();
    Q_EMIT sessionChanged();
    qCInfo(lcApp) << "Logged in as" << displayName() << "id" << userId();
}

} // namespace qm
