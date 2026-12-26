#include <QCryptographicHash>
#include "ServerApp.h"
#include "admin/ActivityHistory.h"
#include <QTimer>

#include <QDir>
#include <QFile>
#include <QSslCertificate>
#include <QSslKey>
#include <QtGlobal>
#include <QThread>

#include "common/Ids.h"
#include "common/EnvelopeFactory.h"
#include "common/Logger.h"
#include "dispatch/Dispatcher.h"
#include "net/ConnectionManager.h"
#include "net/SessionRegistry.h"
#include "services/AuthService.h"
#include "services/ChannelService.h"
#include "services/ChatService.h"
#include "services/FileService.h"
#include "services/FolderService.h"
#include "services/MeetingService.h"
#include "services/UserService.h"
#include "storage/StorageManager.h"
#include "rtc/RtcConfig.h"
#include "streaming/HttpMediaServer.h"
#include "streaming/Sfu.h"
#include "streaming/AudioArchive.h"

namespace qm {

ServerApp::ServerApp(const ServerSettings &settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    if (m_settings.dataDir.isEmpty())
        m_settings.dataDir = QDir::homePath() + QStringLiteral("/.qtmeet/data");
    QDir().mkpath(m_settings.dataDir);
    m_activity=std::make_unique<ActivityHistory>(m_settings.dataDir);
    auto *timer=new QTimer(this);
    connect(timer,&QTimer::timeout,this,[this] { m_activity->flush(); });
    timer->start(1000);
    m_channels = std::make_unique<ChannelService>(nullptr, nullptr, m_settings.dataDir + "/channels.json");
}

ServerApp::~ServerApp()
{
    stop();
}

bool ServerApp::beginStart(QSslConfiguration &ssl)
{
    if (m_settings.dataDir.isEmpty())
        m_settings.dataDir = QDir::homePath() + QStringLiteral("/.qtmeet/data");
    QDir().mkpath(m_settings.dataDir);
    QDir().mkpath(m_settings.dataDir + QStringLiteral("/blobs"));

    ssl = loadSsl();
    if (ssl.localCertificate().isNull() || ssl.privateKey().isNull()) {
        Q_EMIT errorOccurred(QStringLiteral("TLS certificate/key missing. Expected:\n%1\n%2")
                                 .arg(m_settings.certFile, m_settings.keyFile));
        return false;
    }

    buildComponents();
    return true;
}

void ServerApp::failStart(const QString &error)
{
    Q_EMIT errorOccurred(error);
    stop();
}

// Keep QObject ownership and listener setup on the application thread. The
// storage worker completes each step before the next continuation is queued.
void ServerApp::startAsync()
{
    if (m_running || m_starting) return;
    m_starting=true;
    Q_EMIT startingChanged();
    QTimer::singleShot(0,this,[this] {
        if (!m_starting) return;
        QSslConfiguration ssl;
        if (!beginStart(ssl)) { stop(); return; }
        auto *store=m_storage.get();
        store->start().then(this,[this,store,ssl](bool ok) {
            if (!m_starting || store!=m_storage.get()) return;
            if (!ok) return failStart(store->schemaStatus().isEmpty() ? tr("Could not open the server database.") : store->schemaStatus());
            store->ensureNews().then(this,[this,store,ssl](const QPair<UserId,ConversationId> &news) {
                if (!m_starting || store!=m_storage.get()) return;
                m_news=news;
                if (!news.second) return failStart(tr("Could not initialize Admin news."));
                store->account(0,{{"op","TICK"}},true).then(this,[this,store,ssl](const QVariantMap &) {
                    if (!m_starting || store!=m_storage.get() || !bindServices(ssl)) return;
                    store->clearTemporaryMeetings().then(this,[this,store](bool cleared) {
                        if (m_starting && store==m_storage.get()) finishStart(cleared);
                    });
                });
            });
        });
    });
}

bool ServerApp::start()
{
    if (m_running) return true;
    if (m_starting) return false;
    QSslConfiguration ssl;
    if (!beginStart(ssl)) return false;
    if (!m_storage->start().result()) {
        Q_EMIT errorOccurred(!m_storage->schemaStatus().isEmpty() ? m_storage->schemaStatus() : QStringLiteral("Cannot open database %1")
                                 .arg(m_settings.database.postgres ? m_settings.database.name : QDir::toNativeSeparators(databasePath())));
        stop();
        return false;
    }
    m_news = m_storage->ensureNews().result();
    if (!m_news.second) {
        Q_EMIT errorOccurred(tr("Could not initialize Admin news."));
        stop();
        return false;
    }
    m_storage->account(0,{{"op","TICK"}},true).waitForFinished();
    return bindServices(ssl) && finishStart(m_storage->clearTemporaryMeetings().result());
}

bool ServerApp::bindServices(const QSslConfiguration &ssl)
{
    if (m_firstDatabase) {
        m_settings.database.postgres=m_storage->usesPostgres();
        m_firstDatabase=false;
    }
    m_http->setAutomation(m_chat.get(),m_sessions.get());
    registerHandlers();

    const int netThreads = m_settings.netThreads > 0
                               ? m_settings.netThreads
                               : qMax(1, QThread::idealThreadCount() / 2);

    m_channels->enableStations(ssl.localCertificate().digest(QCryptographicHash::Sha256));
    m_connections = std::make_unique<ConnectionManager>(netThreads, ssl, m_sessions.get());
    connect(m_connections.get(), &ConnectionManager::envelopeReceived, m_dispatcher.get(),
            [this](ConnId conn,const proto::Envelope &frame) {
                m_activity->traffic(frame.ByteSizeLong());
                // Keep station media ordered, outside the sign-in and chat worker pool.
                if (m_channels->stationMessage(conn,frame)) return;
                m_activity->request(m_sessions->username(m_sessions->userOf(conn)));
                m_dispatcher->dispatch(conn,frame);
            });
    const auto traffic=[this](qint64 bytes,bool error,const QString &reason){ m_activity->traffic(bytes,error,reason); };
    connect(m_sessions.get(),&SessionRegistry::responseBytes,this,traffic);
    connect(m_http.get(),&HttpMediaServer::traffic,this,traffic);
    connect(m_sfu.get(),&Sfu::mediaUsage,this,[this](const QString &,quint64,const QString &,qint64 bytes) {
        m_activity->traffic(bytes);
    });
    connect(m_http.get(), &HttpMediaServer::requestReceived,this,[this] { m_activity->request(); });
    connect(m_connections.get(), &ConnectionManager::connectionOpened,
            m_dispatcher.get(), &Dispatcher::onConnectionOpened);
    connect(m_connections.get(), &ConnectionManager::connectionClosed,
            m_dispatcher.get(), &Dispatcher::onConnectionClosed);

    if (!m_connections->start(m_settings.bindAddress, m_settings.tcpPort)) {
        Q_EMIT errorOccurred(QStringLiteral("Failed to listen on TCP %1").arg(m_settings.tcpPort));
        stop();
        return false;
    }

    connect(m_connections.get(), &ConnectionManager::connectionClosed, this, [this](ConnId conn) {
        if (m_channels) m_channels->stationDisconnected(conn);
        if (m_http) m_http->revokeConnection(conn);
        if (m_files)
            m_files->abortUploadsOf(conn);
    });

    if (!m_http->start(m_settings.bindAddress, m_settings.httpPort)) {
        const QString msg =
            QStringLiteral(
                "HTTP media server did not start on port %1. "
                "Video/audio playback and attachment downloads will fail. "
                "Check the bind address and whether another program is using this port.")
                .arg(m_settings.httpPort);
        Q_EMIT errorOccurred(msg);
    }

    return true;
}

bool ServerApp::finishStart(bool cleared)
{
    // Only after binding the service port: another instance may own the data directory.
    if (!cleared) {
        Q_EMIT errorOccurred(tr("Could not clear interrupted meeting rooms."));
        stop();
        return false;
    }
    if (m_starting) m_channels->startConfiguredAsync([this] { ready(); });
    else { m_channels->startConfigured(); ready(); }
    return true;
}

void ServerApp::ready()
{
    if (m_starting) {
        m_starting=false;
        Q_EMIT startingChanged();
    }
    m_running = true;
    Q_EMIT runningChanged();
    qCInfo(lcApp) << "QtMeetServer started on port" << m_settings.tcpPort;
}

void ServerApp::stop()
{
    if (m_starting) {
        m_starting=false;
        Q_EMIT startingChanged();
    }
    if (m_connections)
        m_connections->stop();
    if (m_dispatcher)
        m_dispatcher->shutdown();
    if (m_http)
        m_http->stop();

    m_channels = std::make_unique<ChannelService>(nullptr, nullptr, m_settings.dataDir + "/channels.json");
    m_channels->setDefaultBitrateKbps(m_settings.defaultChannelBitrateKbps);
    if (m_running && m_storage) m_storage->clearTemporaryMeetings().waitForFinished();
    m_meetings.reset();
    m_folders.reset();
    m_files.reset();
    m_chat.reset();
    m_users.reset();
    m_auth.reset();
    m_sfu.reset();
    m_archive.reset();
    m_http.reset();
    m_connections.reset();
    m_dispatcher.reset();
    m_sessions.reset();
    m_storage.reset();

    m_activity->flush();
    if (m_running) {
        m_running = false;
        Q_EMIT runningChanged();
    }
}

void ServerApp::flushActivity()
{
    m_activity->flush();
}

bool ServerApp::isRunning() const
{
    return m_running;
}

void ServerApp::setHostedFolder(const QString &absolutePath)
{
    if (m_settings.hostedFolder == absolutePath)
        return;
    m_settings.hostedFolder = absolutePath;
    if (m_folders)
        m_folders->setRoot(absolutePath);
    if (m_http)
        m_http->setHostedRoot(absolutePath);
    Q_EMIT hostedFolderChanged();
}

QString ServerApp::hostedFolder() const
{
    return m_settings.hostedFolder;
}

void ServerApp::setAutoAccept(bool enabled)
{
    m_settings.autoAccept = enabled;
    if (m_auth) m_auth->setSettings(m_settings);
}

bool ServerApp::restrictAccount(quint64 user, qint64 until)
{
    return m_running && m_auth && m_auth->restrictAccount(user,until);
}

bool ServerApp::sendDirect(quint64 peer, const QString &text, quint64 replyTo, const FileRecord *file)
{
    if (!m_running || !m_chat || !peer || (!file && text.trimmed().isEmpty()) || text.size()>8192) return false;
    const auto target=m_storage->userById(peer).result();
    if (!target || !target->approved || !target->service.isEmpty()) return false;
    const auto room=m_storage->directConversation(adminId(),peer).result();
    if (!room) return false;
    if (file && (!file->complete || file->owner!=adminId() || !m_storage->saveFile(*file).result())) return false;
    return m_chat->publish(adminId(),room,text.trimmed(),file ? *file : FileRecord{},replyTo).id;
}

void ServerApp::directAction(quint64 peer, quint64 message, const QString &action, const QString &emoji)
{
    if (!m_running || !m_chat || !peer || !message) return;
    const bool announcement=peer==adminId() && action=="edit";
    const auto target=m_storage->userById(peer).result();
    if (!announcement && (!target || !target->approved || !target->service.isEmpty())) return;
    const auto room=announcement ? m_news.second : m_storage->directConversation(adminId(),peer).result();
    if (!room) return;
    // Use the same membership, reaction and authorship checks as a connected client.
    auto envelope=EnvelopeFactory::event();
    auto *a=envelope.mutable_chat_action();
    if (action=="react") { a->set_kind(proto::ChatAction::REACT); a->set_reaction(emoji.toStdString()); }
    else if (action=="edit") { a->set_kind(proto::ChatAction::EDIT); a->set_replacement_text(emoji.toStdString()); }
    else if (action=="pin") a->set_kind(proto::ChatAction::PIN);
    else if (action=="unpin") a->set_kind(proto::ChatAction::UNPIN);
    else if (action=="delete") a->set_kind(proto::ChatAction::DELETE_MESSAGE);
    else if (action=="read") a->set_kind(proto::ChatAction::READ);
    else return;
    a->set_conversation_id(room);
    a->set_message_id(message);
    RequestContext actor;
    actor.user=adminId();
    m_chat->handle(actor,envelope);
}

bool ServerApp::postNews(const QString &text)
{
    return m_running && m_chat && !text.trimmed().isEmpty() && text.size()<=8192
        && m_chat->publish(m_news.first,m_news.second,text.trimmed(),{}).id;
}

bool ServerApp::resetPassword(quint64 user, const QString &password)
{
    return m_auth && m_auth->resetPassword(user, password);
}

void ServerApp::setMulticastVideo(bool enabled, int ttl)
{
    ttl = qBound(1,ttl,32);
    if (m_settings.multicastVideo == enabled && m_settings.multicastTtl == ttl) return;
    m_settings.multicastVideo = enabled;
    m_settings.multicastTtl = ttl;
    if (m_sfu) m_sfu->setMulticastVideo(enabled,ttl);
    if (m_auth) m_auth->setSettings(m_settings);
    Q_EMIT transportModeChanged();
}

QVariantMap ServerApp::multicastStats() const
{
    return m_sfu ? m_sfu->multicastStats() : QVariantMap{};
}

void ServerApp::setTransportMode(TransportMode mode)
{
    if (m_settings.transportMode == mode)
        return;
    m_settings.transportMode = mode;
    if (m_auth)
        m_auth->setSettings(m_settings);
    if (m_channels)
        m_channels->setTransportMode(mode);
    Q_EMIT transportModeChanged();
}

TransportMode ServerApp::transportMode() const
{
    return m_settings.transportMode;
}

void ServerApp::setDefaultChannelBitrateKbps(int kbps)
{
    const int clamped = qBound(200, kbps, 8000);
    if (m_settings.defaultChannelBitrateKbps == clamped)
        return;
    m_settings.defaultChannelBitrateKbps = clamped;
    if (m_auth)
        m_auth->setSettings(m_settings);
    if (m_channels)
        m_channels->setDefaultBitrateKbps(clamped);
}

int ServerApp::defaultChannelBitrateKbps() const
{
    return m_settings.defaultChannelBitrateKbps;
}

void ServerApp::setDefaultCallBitrateKbps(int kbps)
{
    const int clamped = qBound(200, kbps, 8000);
    if (m_settings.defaultCallBitrateKbps == clamped)
        return;
    m_settings.defaultCallBitrateKbps = clamped;
    if (m_auth)
        m_auth->setSettings(m_settings);
    Q_EMIT transportModeChanged();
}

int ServerApp::defaultCallBitrateKbps() const
{
    return m_settings.defaultCallBitrateKbps;
}

void ServerApp::setDefaultMeetingBitrateKbps(int kbps)
{
    const int clamped = qBound(200, kbps, 8000);
    if (m_settings.defaultMeetingBitrateKbps == clamped)
        return;
    m_settings.defaultMeetingBitrateKbps = clamped;
    if (m_auth)
        m_auth->setSettings(m_settings);
    Q_EMIT transportModeChanged();
}

int ServerApp::defaultMeetingBitrateKbps() const
{
    return m_settings.defaultMeetingBitrateKbps;
}

bool ServerApp::httpMediaListening() const
{
    return m_http && m_http->isListening();
}

SessionRegistry *ServerApp::sessions() const
{
    return m_sessions.get();
}

ConnectionManager *ServerApp::connections() const
{
    return m_connections.get();
}

ChannelService *ServerApp::channels() const
{
    return m_channels.get();
}

StorageManager *ServerApp::storage() const
{
    return m_storage.get();
}

const ServerSettings &ServerApp::settings() const
{
    return m_settings;
}

QString ServerApp::databasePath() const
{
    return m_settings.dataDir + QStringLiteral("/qtmeet.db");
}

void ServerApp::buildComponents()
{
    m_storage = std::make_unique<StorageManager>(databasePath());
    m_storage->setDatabase(m_settings.database);
    if (m_firstDatabase) m_storage->tryPostgresFirst();
    m_storage->setMeetingScope(m_settings.tcpPort);
    m_sessions = std::make_unique<SessionRegistry>();
    auto *storage=m_storage.get();
    connect(storage,&StorageManager::accountChanged,this,[this,storage](quint64 user) {
        if (!m_running || storage!=m_storage.get()) return;
        auto e=EnvelopeFactory::event();
        e.mutable_account_changed();
        if (user) m_sessions->sendTo(user,e);
        else m_sessions->broadcastAll(e);
    });
    connect(storage,&StorageManager::pinRemoved,this,[this,storage](quint64 room,quint64 message) {
        if (!m_running || storage!=m_storage.get()) return;
        storage->members(room).then(this,[this,storage,room,message](const QList<UserId> &members) {
            if (!m_running || storage!=m_storage.get()) return;
            auto e=EnvelopeFactory::event();
            auto *a=e.mutable_chat_action();
            a->set_kind(proto::ChatAction::UNPIN);
            a->set_conversation_id(room);
            a->set_message_id(message);
            m_sessions->broadcast(members,e);
        });
    });
    connect(storage,&StorageManager::privateNews,this,[this,storage](quint64 user,const proto::ChatEvt &message) {
        if (!m_running || storage!=m_storage.get()) return;
        auto e=EnvelopeFactory::event();
        *e.mutable_chat_evt()=message;
        m_sessions->sendTo(user,e);
    });
    connect(storage,&StorageManager::attachmentExpired,this,[this,storage](quint64 user,quint64 room,quint64 id,const QString &text) {
        if (!m_running || storage!=m_storage.get()) return;
        auto e=EnvelopeFactory::event();
        auto *a=e.mutable_chat_action();
        a->set_kind(proto::ChatAction::ATTACHMENT_EXPIRED);
        a->set_conversation_id(room);
        a->set_message_id(id);
        a->set_replacement_text(text.toStdString());
        m_sessions->sendTo(user,e);
    });
    connect(m_sessions.get(),&SessionRegistry::userOnline,storage,[storage](UserId id) {
        storage->recordActivity({id});
    });
    auto *focus=new QTimer(storage);
    connect(focus,&QTimer::timeout,storage,[this,storage] {
        if (!m_running || storage!=m_storage.get()) return;
        const auto members=m_sessions->onlineUsers();
        QSet<UserId> active;
        for (const auto id:members) if (m_sessions->chatActive(id)) active.insert(id);
        if (!members.isEmpty()) storage->recordActivity(members,active,15);
    });
    focus->start(15000);
    auto *maintenance=new QTimer(storage);
    const auto sweep=[this,storage] {
        if (!m_running || storage!=m_storage.get()) return;
        QStringList online;
        for (auto id:m_sessions->onlineUsers()) online.append(QString::number(id));
        storage->account(0,{{"op","EXPIRE_INACTIVE"},{"online",online}},true).then(storage,[](const QVariantMap &result) {
            if (result.contains("error")) qWarning("Inactive account cleanup rolled back");
            else if (!result["expired"].toList().isEmpty())
                qInfo() << "Expired inactive accounts" << result["expired"].toList().size();
        });
        storage->storageReport(StorageManager::Automatic);
    };
    connect(maintenance,&QTimer::timeout,storage,sweep);
    maintenance->start(15*60*1000);
    QTimer::singleShot(10000,storage,sweep);
    auto *expiry=new QTimer(storage);
    connect(expiry,&QTimer::timeout,storage,[this,storage] {
        if (m_running) storage->account(0,{{"op","TICK"}},true);
    });
    expiry->start(30000);
    m_http = std::make_unique<HttpMediaServer>(m_storage.get());
    m_http->setBlobDir(m_settings.dataDir + QStringLiteral("/blobs"));
    m_http->setHostedRoot(m_settings.hostedFolder);

    const int handlers = m_settings.handlerThreads > 0
                             ? m_settings.handlerThreads
                             : qMax(2, QThread::idealThreadCount());
    m_dispatcher = std::make_unique<Dispatcher>(m_sessions.get(), handlers);

    m_auth = std::make_unique<AuthService>(m_storage.get(), m_sessions.get(), m_http.get(), m_settings);
    m_users = std::make_unique<UserService>(m_storage.get(), m_sessions.get());
    m_chat = std::make_unique<ChatService>(m_storage.get(), m_sessions.get());
    m_files = std::make_unique<FileService>(m_storage.get(), m_sessions.get());
    m_folders = std::make_unique<FolderService>(m_sessions.get(), m_http.get());
    m_folders->setRoot(m_settings.hostedFolder);

    RtcConfig rtc;
    const auto &bind = m_settings.bindAddress;
    if (!bind.isNull() && bind != QHostAddress::Any && bind != QHostAddress::AnyIPv4
        && bind != QHostAddress::AnyIPv6)
        rtc.bindAddress = bind.toString();
    rtc.portRangeBegin = m_settings.rtcPortMin;
    rtc.portRangeEnd = m_settings.rtcPortMax;
    m_sfu = std::make_unique<Sfu>(rtc);
    m_sfu->setMulticastVideo(m_settings.multicastVideo,m_settings.multicastTtl);
    m_meetings = std::make_unique<MeetingService>(m_storage.get(), m_sessions.get(), m_sfu.get());
    m_archive=std::make_unique<AudioArchive>(m_settings.dataDir+"/audio-audit",m_sfu.get());
    connect(m_archive.get(),&AudioArchive::speaking,m_meetings.get(),&MeetingService::speaking,Qt::QueuedConnection);
    m_channels = std::make_unique<ChannelService>(
        m_sessions.get(), m_sfu.get(), m_settings.dataDir + QStringLiteral("/channels.json"));
    m_channels->setTransportMode(m_settings.transportMode);
    m_channels->setStorage(m_storage.get());
    m_channels->setDefaultBitrateKbps(m_settings.defaultChannelBitrateKbps);

    connect(m_sessions.get(),&SessionRegistry::chatActivityChanged,m_users.get(),&UserService::publishPresence);
    // Only keep user IDs in memory. Historical buckets store the peak count.
    const auto foreground=std::make_shared<QSet<UserId>>();
    connect(m_sessions.get(),&SessionRegistry::chatActivityChanged,m_sessions.get(),[this,foreground](UserId id) {
        if (m_sessions->chatActive(id)) foreground->insert(id);
        else foreground->remove(id);
        m_activity->observeActive(foreground->size());
    });
    connect(m_sessions.get(),&SessionRegistry::userOffline,m_sessions.get(),[foreground](UserId id) {
        foreground->remove(id);
    });
    connect(expiry,&QTimer::timeout,m_sessions.get(),[this,foreground] {
        m_activity->observeActive(foreground->size());
    });
    m_dispatcher->registerHandler(proto::Envelope::kPresenceEvt,m_users.get());
    connect(m_sessions.get(), &SessionRegistry::userOffline, m_meetings.get(),
            &MeetingService::onUserOffline);
    connect(m_sessions.get(), &SessionRegistry::userOffline, m_channels.get(),
            &ChannelService::onUserOffline);
}

void ServerApp::registerHandlers()
{
    m_dispatcher->registerHandler(proto::Envelope::kLoginReq, m_auth.get());
    m_dispatcher->registerHandler(proto::Envelope::kLogout, m_auth.get());
    m_dispatcher->registerHandler(proto::Envelope::kUserSearchReq, m_users.get());
    m_dispatcher->registerHandler(proto::Envelope::kAccountRequest,m_chat.get());
    m_dispatcher->registerHandler(proto::Envelope::kPersonalRequest, m_chat.get());
    m_dispatcher->registerHandler(proto::Envelope::kSpaceRequest, m_chat.get());
    m_dispatcher->registerHandler(proto::Envelope::kChatAction, m_chat.get());
    m_dispatcher->registerHandler(proto::Envelope::kChatSend, m_chat.get());
    m_dispatcher->registerHandler(proto::Envelope::kChatSearchReq,m_chat.get());
    m_dispatcher->registerHandler(proto::Envelope::kChatHistoryReq, m_chat.get());
    m_dispatcher->registerHandler(proto::Envelope::kFileOffer, m_files.get());
    m_dispatcher->registerHandler(proto::Envelope::kFileChunk, m_files.get());
    m_dispatcher->registerHandler(proto::Envelope::kFileDone, m_files.get());
    m_dispatcher->registerHandler(proto::Envelope::kDirListReq, m_folders.get());
    m_dispatcher->registerHandler(proto::Envelope::kCallInvite, m_meetings.get());
    m_dispatcher->registerHandler(proto::Envelope::kCallAnswer, m_meetings.get());
    m_dispatcher->registerHandler(proto::Envelope::kCallHangup, m_meetings.get());
    m_dispatcher->registerHandler(proto::Envelope::kRtcSignal, m_meetings.get());
    m_dispatcher->registerHandler(proto::Envelope::kMediaState, m_meetings.get());
    m_dispatcher->registerHandler(proto::Envelope::kHuddle,m_meetings.get());
    m_dispatcher->registerHandler(proto::Envelope::kMeetingCreate, m_meetings.get());
    m_dispatcher->registerHandler(proto::Envelope::kMeetingJoin, m_meetings.get());
    m_dispatcher->registerHandler(proto::Envelope::kMeetingLeave, m_meetings.get());
    m_dispatcher->registerHandler(proto::Envelope::kChannelListReq, m_channels.get());
    m_dispatcher->registerHandler(proto::Envelope::kChannelJoin, m_channels.get());
    m_dispatcher->registerHandler(proto::Envelope::kChannelLeave, m_channels.get());
    m_dispatcher->registerHandler(proto::Envelope::kChannelBandwidth, m_channels.get());
}

QSslConfiguration ServerApp::loadSsl() const
{
    QSslConfiguration conf = QSslConfiguration::defaultConfiguration();

    QFile certFile(m_settings.certFile);
    QFile keyFile(m_settings.keyFile);
    if (!certFile.open(QIODevice::ReadOnly) || !keyFile.open(QIODevice::ReadOnly)) {
        qCWarning(lcApp) << "Cannot open TLS files" << m_settings.certFile << m_settings.keyFile;
        return conf;
    }

    const QSslCertificate cert(&certFile, QSsl::Pem);
    const QSslKey key(&keyFile, QSsl::Rsa, QSsl::Pem);
    conf.setLocalCertificate(cert);
    conf.setPrivateKey(key);
    conf.setPeerVerifyMode(QSslSocket::VerifyNone);
    return conf;
}

} // namespace qm
