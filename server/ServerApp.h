#pragma once

#include <QObject>
#include <QVariantMap>
#include <QSslConfiguration>

#include <memory>

#include "common/AppConfig.h"

namespace qm {

class ActivityHistory;
class AuthService;
class ChannelService;
class ChatService;
class ConnectionManager;
class Dispatcher;
class FileService;
struct FileRecord;
class FolderService;
class HttpMediaServer;
class MeetingService;
class SessionRegistry;
class Sfu;
class AudioArchive;
class StorageManager;
class UserService;

/// Aim: server composition root. Builds every component, wires signals between them,
/// owns their threads and controls start / stop order.
class ServerApp : public QObject
{
    Q_OBJECT

public:
    explicit ServerApp(const ServerSettings &settings, QObject *parent = nullptr);
    ~ServerApp() override;

    bool start();
    void startAsync();
    bool starting() const { return m_starting; }
    void stop();
    bool isRunning() const;
    void flushActivity();

    void    setHostedFolder(const QString &absolutePath);
    QString hostedFolder() const;
    bool    httpMediaListening() const;

    void setAutoAccept(bool enabled);
    bool restrictAccount(quint64 user, qint64 until);
    quint64 adminId() const { return m_news.first; }
    bool sendDirect(quint64 peer, const QString &text, quint64 replyTo=0, const FileRecord *file=nullptr);
    void directAction(quint64 peer, quint64 message, const QString &action, const QString &emoji);
    bool postNews(const QString &message);
    bool resetPassword(quint64 user, const QString &password);
    void          setMulticastVideo(bool enabled, int ttl);
    QVariantMap   multicastStats() const;
    void          setTransportMode(TransportMode mode);
    TransportMode transportMode() const;
    void          setDefaultChannelBitrateKbps(int kbps);
    int           defaultChannelBitrateKbps() const;
    void          setDefaultCallBitrateKbps(int kbps);
    int           defaultCallBitrateKbps() const;
    void          setDefaultMeetingBitrateKbps(int kbps);
    int           defaultMeetingBitrateKbps() const;

    SessionRegistry   *sessions() const;
    ConnectionManager *connections() const;
    ChannelService    *channels() const;
    StorageManager    *storage() const;
    const ServerSettings &settings() const;
    void setPorts(quint16 tcp, quint16 http, quint16 low, quint16 high) {
        if (m_running) return;
        m_settings.tcpPort=tcp;
        m_settings.httpPort=http;
        m_settings.rtcPortMin=low;
        m_settings.rtcPortMax=high;
    }
    void preferPostgresOnInstall() { m_firstDatabase=true; m_settings.database.postgres=true; }
    void setDatabase(const DatabaseSettings &db) {
        if (!m_running && !m_starting) { m_settings.database = db; m_firstDatabase=false; }
    }

Q_SIGNALS:
    void runningChanged();
    void startingChanged();
    void hostedFolderChanged();
    void transportModeChanged();
    void errorOccurred(const QString &message);

private:
    bool beginStart(QSslConfiguration &ssl);
    bool bindServices(const QSslConfiguration &ssl);
    bool finishStart(bool cleared);
    void ready();
    void failStart(const QString &error);
    bool m_starting=false;
    void              buildComponents();
    void              registerHandlers();
    QSslConfiguration loadSsl() const;
    QString           databasePath() const;

    bool m_firstDatabase=false;
    ServerSettings m_settings;
    std::unique_ptr<ActivityHistory> m_activity;
    bool           m_running = false;

    QPair<quint64,quint64> m_news;
    std::unique_ptr<StorageManager>    m_storage;
    std::unique_ptr<SessionRegistry>   m_sessions;
    std::unique_ptr<Dispatcher>        m_dispatcher;
    std::unique_ptr<ConnectionManager> m_connections;
    std::unique_ptr<HttpMediaServer>   m_http;
    std::unique_ptr<AudioArchive> m_archive;
    std::unique_ptr<Sfu>               m_sfu;

    std::unique_ptr<AuthService>       m_auth;
    std::unique_ptr<UserService>       m_users;
    std::unique_ptr<ChatService>       m_chat;
    std::unique_ptr<FileService>       m_files;
    std::unique_ptr<MeetingService>    m_meetings;
    std::unique_ptr<FolderService>     m_folders;
    std::unique_ptr<ChannelService>    m_channels;
};

} // namespace qm
