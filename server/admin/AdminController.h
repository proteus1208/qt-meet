#pragma once
#include <QColor>
#include <QSet>

#include "ChannelPreview.h"
#include "NetworkHistory.h"
#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVariantList>

class QTimer;

namespace qm {
struct UserRecord;

class ServerApp;

/// Aim: QML facade of the server admin window: pick the hosted folder, start / stop,
/// choose Direct vs Multicast delivery, manage IPTV live channels.
class AdminController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList bots READ bots NOTIFY botsChanged)
    Q_PROPERTY(QVariantList spaces READ spaces NOTIFY spacesChanged)
    Q_PROPERTY(qm::ChannelPreview *preview READ preview CONSTANT)
    Q_PROPERTY(QVariantList networkHistory READ networkHistory NOTIFY networkChanged)
    Q_PROPERTY(bool networkAvailable READ networkAvailable NOTIFY networkChanged)
    Q_PROPERTY(QString hostedFolder READ hostedFolder NOTIFY hostedFolderChanged)
    Q_PROPERTY(bool autoAccept READ autoAccept WRITE setAutoAccept NOTIFY autoAcceptChanged)
    Q_PROPERTY(bool starting READ starting NOTIFY startingChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QVariantList onlineUsers READ onlineUsers NOTIFY statsChanged)
    Q_PROPERTY(int connectionCount READ connectionCount NOTIFY statsChanged)
    Q_PROPERTY(QString listenInfo READ listenInfo NOTIFY runningChanged)
    Q_PROPERTY(QVariantList streamingServers READ streamingServers NOTIFY channelsChanged)
    Q_PROPERTY(QVariantList channels READ channels NOTIFY channelsChanged)
    Q_PROPERTY(QStringList videoSourceLabels READ videoSourceLabels NOTIFY sourcesChanged)
    Q_PROPERTY(QStringList audioSourceLabels READ audioSourceLabels NOTIFY sourcesChanged)
    Q_PROPERTY(bool multicastVideo READ multicastVideo WRITE setMulticastVideo NOTIFY transportModeChanged)
    Q_PROPERTY(int multicastTtl READ multicastTtl WRITE setMulticastTtl NOTIFY transportModeChanged)
    Q_PROPERTY(bool multicastSupported READ multicastSupported CONSTANT)
    Q_PROPERTY(QVariantMap multicastStats READ multicastStats NOTIFY multicastStatsChanged)
    Q_PROPERTY(int transportMode READ transportMode WRITE setTransportMode NOTIFY transportModeChanged)
    Q_PROPERTY(int defaultChannelBitrateKbps READ defaultChannelBitrateKbps
               WRITE setDefaultChannelBitrateKbps NOTIFY transportModeChanged)
    Q_PROPERTY(int defaultCallBitrateKbps READ defaultCallBitrateKbps
               WRITE setDefaultCallBitrateKbps NOTIFY transportModeChanged)
    Q_PROPERTY(int defaultMeetingBitrateKbps READ defaultMeetingBitrateKbps
               WRITE setDefaultMeetingBitrateKbps NOTIFY transportModeChanged)
    Q_PROPERTY(QStringList transportModeLabels READ transportModeLabels CONSTANT)

public:
    AdminController(ServerApp *server, const QString &configPath, QObject *parent = nullptr);

    ChannelPreview *preview() { return &m_preview; }
    QVariantList networkHistory() const { return m_history.samples(); }
    bool networkAvailable() const { return m_history.available(); }
    Q_INVOKABLE void previewCapture(int video, int audio, QVideoSink *sink);
    QString      hostedFolder() const;
    bool         running() const;
    bool starting() const;
    Q_INVOKABLE void portrait(qint64 user,qint64 revision);
    QVariantList onlineUsers() const;
    int          connectionCount() const;
    QString      listenInfo() const;
    QVariantList channels() const;
    QVariantList streamingServers() const;
    Q_INVOKABLE QString pairStreamingServer(const QString &name);
    Q_INVOKABLE bool revokeStreamingServer(const QString &id);
    QStringList  videoSourceLabels() const;
    QStringList  audioSourceLabels() const;
    bool multicastVideo() const;
    void setMulticastVideo(bool enabled);
    int multicastTtl() const;
    void setMulticastTtl(int ttl);
    bool multicastSupported() const;
    QVariantMap multicastStats() const;
    int          transportMode() const;
    void         setTransportMode(int mode);
    int          defaultChannelBitrateKbps() const;
    void         setDefaultChannelBitrateKbps(int kbps);
    int          defaultCallBitrateKbps() const;
    void         setDefaultCallBitrateKbps(int kbps);
    int          defaultMeetingBitrateKbps() const;
    void         setDefaultMeetingBitrateKbps(int kbps);
    QStringList  transportModeLabels() const;

    bool autoAccept() const;
    void setAutoAccept(bool enabled);
    Q_INVOKABLE bool approveUser(quint64 user);
    Q_INVOKABLE bool resetPassword(quint64 user, const QString &password);
    Q_INVOKABLE QVariantMap folderDisk(const QUrl &folder) const;
    Q_INVOKABLE void setAttachmentFolder(const QUrl &folder,qint64 quota,bool create);
    Q_INVOKABLE void refreshVolumes();
    Q_INVOKABLE void inspectStorage(bool clean = false);
    Q_INVOKABLE QUrl noticeUrl(const QString &asset) const;
    Q_INVOKABLE void manageAccount(qint64 uid, const QVariantMap &request);
    Q_INVOKABLE void searchAudit(qint64 chat, const QString &query, bool removedOnly, qint64 after = 0,int category=0,qint64 fromMs=0,qint64 untilMs=0,bool hideDeleted=false);
    Q_INVOKABLE void requestActivity(int days,bool force=false);
    Q_INVOKABLE void requestAudioAudit();
    Q_INVOKABLE QVariantList ports() const;
    Q_INVOKABLE QString configurePorts(int tcp, int http, int low, int high);
    Q_INVOKABLE void styleComposer(QObject *document,const QVariantList &tiles,const QColor &color);
    Q_INVOKABLE void refreshUsage();
    Q_INVOKABLE void readDatabaseSize();
    Q_INVOKABLE QVariantMap databaseSettings() const;
    Q_INVOKABLE void databaseAction(const QVariantMap &values, const QString &action);
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void chooseFolder(const QUrl &folder);

    Q_INVOKABLE void analyzeFeed(const QString &location, const QString &format);
    Q_INVOKABLE QString saveFeedGroup(const QString &anchor, const QString &location,
                                       const QString &format, const QVariantList &rows);
    Q_INVOKABLE bool saveFeed(const QString &id, const QString &name, const QString &location,
                              const QString &format, int video, int audio, int bitrate);
    Q_INVOKABLE void refreshSources();
    Q_INVOKABLE QString channelPoster(const QString &id);
    Q_INVOKABLE void refreshChannels();
    /// videoIndex / audioIndex: 0 = None, 1..N = device from refreshSources lists.
    Q_INVOKABLE bool addChannel(const QString &name, int videoIndex, int audioIndex,
                                int bitrateKbps = 0);
    Q_INVOKABLE bool updateChannel(const QString &channelId, const QString &name, int videoIndex,
                                   int audioIndex, int bitrateKbps = 0);
    Q_INVOKABLE bool removeChannel(const QString &channelId);
    Q_INVOKABLE bool startChannel(const QString &channelId);
    Q_INVOKABLE bool stopChannel(const QString &channelId);
    Q_INVOKABLE QString setStreamHandle(const QString &id,const QString &handle);
    Q_INVOKABLE bool allowChannelRecording(const QString &channelId, bool allowed);
    Q_INVOKABLE bool setChannelBitrate(const QString &channelId, int bitrateKbps);
    /// Match saved source location to combo index (0 = None).
    Q_INVOKABLE int videoSourceIndexForLocation(const QString &location) const;
    Q_INVOKABLE int audioSourceIndexForLocation(const QString &location) const;

    QVariantList bots() const { return m_bots; }
    Q_INVOKABLE QString issueBotKey(const QString &name, qint64 rotate = 0);
    Q_INVOKABLE bool moderate(qint64 id, int hours);
    Q_INVOKABLE void bulkUsers(const QVariantList &ids, const QString &action, const QStringList &confirmed);
    Q_INVOKABLE bool savePermissions(quint64 id,const QString &role,bool groups,bool channels, bool admin = false);
    Q_INVOKABLE bool sendDirect(quint64 peer,const QString &text,quint64 replyTo=0);
    Q_INVOKABLE void sendAttachment(quint64 peer, const QUrl &source, quint64 replyTo=0);
    Q_INVOKABLE void saveAttachment(quint64 peer, quint64 message, const QUrl &target);
    Q_INVOKABLE void directAction(quint64 peer,quint64 message,const QString &action,const QString &emoji=QString());
    Q_INVOKABLE quint64 newsAuthor() const;
    Q_INVOKABLE void loadInbox();
    Q_INVOKABLE void loadThread(quint64 peer,quint64 before=0);
    Q_INVOKABLE bool postNews(const QString &message);
    QVariantList spaces() const { return m_spaces; }
    Q_INVOKABLE void spacePhoto(qint64 id, const QUrl &file);
    Q_INVOKABLE void spaceAction(const QString &action, qint64 id = 0, qint64 target = 0,
                                 const QString &title = {}, bool channel = false);

Q_SIGNALS:
    void bulkFinished(const QString &action,const QVariantMap &result);
    void attachmentFinished(quint64 peer, bool sent);
    void directChanged(quint64 room);
    void inboxReady(const QVariantList &rows);
    void threadReady(quint64 peer,quint64 before,const QVariantList &rows);
    void botsChanged();
    void spacesChanged();
    void spaceError(const QString &message);
    void spaceCreated(qint64 id);
    void networkChanged();
    void usageReady(const QVariantList &rows);
    void databaseSizeReady(qint64 size);
    void databaseResult(bool success, const QString &message);
    void autoAcceptChanged();
    void hostedFolderChanged();
    void volumesReady(const QVariantList &folders);
    void storageReady(const QVariantMap &report);
    void accountReady(qint64 uid, const QVariantMap &payload);
    void audioAuditReady(const QVariantList &rows);
    void activityReady(int days,const QVariantMap &report);
    void auditReady(const QVariantMap &payload);
    void startingChanged();
    void portraitReady(qint64 user,qint64 revision,const QVariantMap &data);
    void runningChanged();
    void statsChanged();
    void channelsChanged();
    void sourcesChanged();
    void feedAnalyzed(const QString &location, const QString &format, const QVariantMap &info);
    void transportModeChanged();
    void multicastStatsChanged();
    void errorOccurred(const QString &message);

private:
    QHash<int,QVariantMap> m_activityCache;
    QSet<int> m_activityJobs;
    qint64 m_sizeAt=0,m_dbBytes=-1;
    int m_sizeEpoch=-1;
    QVariantList m_spaces;
    QVariantList m_bots;
    quint64 m_spaceSession = 0;
    quint64 m_threadRequest = 0;
    bool m_loadingStats=false;
    void refreshStats();
    void applyStats(const QList<UserRecord> &found);
    void bindChannelSignals();
    void bindSessionSignals();
    quint64 m_auditRequest=0;
    void persistSettings();

    ChannelPreview m_preview;
    NetworkHistory m_history;
    ServerApp   *m_server = nullptr;
    QString      m_configPath;
    QTimer      *m_statsTimer = nullptr;
    QVariantList m_onlineUsers;
    int          m_connectionCount = 0;
    QVariantList m_channels;
    QStringList  m_videoLabels;
    QStringList  m_audioLabels;
    QVariantList m_videoSources;
    QVariantList m_audioSources;
};

} // namespace qm
