#pragma once

#include <QFuture>
#include <QObject>
#include <QThread>

#include <functional>
#include <optional>

#include "StorageTypes.h"
#include <QVariantMap>
#include "messages.pb.h"
#include "common/AppConfig.h"

namespace qm {

/// Aim: the single owner of the server database. All queries run on its private thread in
/// submission order; callers on any thread get a QFuture. No other class touches QSqlDatabase.
class StorageManager : public QObject
{
    Q_OBJECT

public:
    explicit StorageManager(const QString &databasePath, QObject *parent = nullptr);
    ~StorageManager() override;

    void setDatabase(const DatabaseSettings &settings) { m_database = settings; }
    void tryPostgresFirst() { m_tryPostgres=true; }
    bool usesPostgres() const { return m_database.postgres; }
    // Read after the start future has completed.
    QString schemaStatus() const { return m_schemaStatus; }
    QFuture<bool> start(bool initialize = true);     // spawns the thread, opens the db, applies migrations
    void          stop();

    QFuture<bool> recordActivity(QList<UserId> online,QSet<UserId> active={},int seconds=0);
    QFuture<qint64> databaseSize();
    QFuture<QVariantList> usageRows();
    QFuture<QVariantMap> account(UserId user, const QVariantMap &request = {}, bool localAdmin = false);
    QFuture<bool> admitCall(UserId caller,UserId other);
    QFuture<bool> meter(UserId user, const QString &kind, qint64 count, qint64 bytes, bool checkOnly = false);
    Q_SIGNAL void pinRemoved(quint64 room,quint64 message);
    Q_SIGNAL void messageChanged(quint64 room);
    Q_SIGNAL void accountChanged(quint64 user);
    Q_SIGNAL void privateNews(quint64 user, const qm::proto::ChatEvt &event);
    // users
    QFuture<std::optional<UserRecord>> userByName(const QString &username);
    QFuture<std::optional<UserRecord>> userById(UserId id);
    QFuture<std::optional<UserRecord>> createUser(const UserRecord &user);
    QFuture<QList<UserRecord>>         searchUsers(const QString &query, int limit, UserId excludeId = 0,
                                                       bool includePending = false);
    QFuture<bool> canReadFile(const QString &fileId, UserId user);
    QFuture<bool> approveUser(UserId id);
    QFuture<bool> updatePassword(UserId id, const QByteArray &salt, const QByteArray &hash);

    // conversations + messages
    QFuture<std::optional<proto::PersonalState>> personal(UserId user, proto::PersonalRequest request = {});
    QFuture<ConversationId> adminDirect(UserId user,ConversationId room,UserId peer);
    QFuture<bool> adminAttachment(const QString &id);
    QFuture<QHash<UserId,qint64>> lastActive(UserId viewer,QList<UserId> users);
    QFuture<QSet<UserId>> presenceExclusions(UserId user,qint64 stamp=0);
    QFuture<bool> savePinOrder(ConversationId room,UserId user,QList<MessageId> order);
    QFuture<bool> blocked(UserId first, UserId second);
    QFuture<ConversationId>         directConversation(UserId a, UserId b);   // get or create
    QFuture<ConversationId>         createMeetingConversation(const QList<UserId> &members);
    QFuture<bool>                   addMember(ConversationId conversation, UserId user);
    QFuture<QPair<UserId,ConversationId>> ensureNews();
    QFuture<bool> setCreationRights(UserId id, const QString &role, bool groups, bool channels, bool admin = false);
    QFuture<QVariantList> adminThread(UserId admin, UserId peer, MessageId before);
    QFuture<bool> subscribeNews(UserId user);
    QFuture<bool> restrictAccount(UserId user, qint64 until);
    QFuture<QString> issueBotKey(const QString &name, UserId rotate = 0);
    QFuture<UserId> botByKey(const QByteArray &key);
    QFuture<bool>                   isMember(ConversationId conversation, UserId user, bool writing = false);
    QFuture<proto::SpaceList>       spaces(UserId actor, const proto::SpaceRequest &request, bool localAdmin = false);
    QFuture<QList<UserId>>          members(ConversationId conversation);
    QFuture<std::optional<proto::ChatSearchRes>> searchMessages(UserId viewer,const proto::ChatSearchReq &request);
    QFuture<QVariantMap> audit(ConversationId room,const QString &query,bool removedOnly,MessageId after=0,int category=0,qint64 fromMs=0,qint64 untilMs=0,bool hideDeleted=false);
    QFuture<QList<RecentChatRecord>> recentChats(UserId user);
    QFuture<MessageRecord>          saveMessage(const MessageRecord &message);
    QFuture<QList<proto::PinPreview>> pins(ConversationId room,UserId viewer,MessageId before);
    QFuture<QList<MessageRecord>>   history(ConversationId conversation, MessageId boundary, int limit, UserId viewer = 0, bool newer = false, MessageId thread = 0);
    QFuture<QVariantMap> messageDates(ConversationId conversation, UserId viewer, const QByteArray &timezone);
    QFuture<QVariantMap> coinStats(qint64 since,int days=0);

    enum Change { MarkRead, Pin, Unpin, Delete, React, Edit };
    QFuture<bool> changeMessage(ConversationId conversation, MessageId id, UserId user, Change change, QString reaction = {});

    // files
    Q_SIGNAL void attachmentExpired(quint64 recipient, quint64 room, quint64 message, const QString &replacement);
    QString defaultAttachmentRoot() const;
    QFuture<QString> attachmentRoot(qint64 size,QString hash={});
    QFuture<QString> setAttachmentFolder(QString path,qint64 quota,bool create);
    QFuture<qint64> storageLimit(UserId owner);
    enum Cleanup { Preview, Automatic, Confirmed };
    QFuture<QVariantList> attachmentVolumes();
    QFuture<QVariantMap> storageReport(Cleanup mode = Preview, qint64 nowMs = 0);
    QFuture<bool>                      saveFile(const FileRecord &file,bool bill=false);
    QFuture<std::optional<FileRecord>> fileById(const QString &fileId);
    QFuture<std::optional<FileRecord>> fileBySha(const QString &sha256);
    QFuture<bool>                      updateFileProgress(const QString &fileId, quint64 received, bool complete);

    // meetings
    QFuture<bool>                         saveMeeting(const MeetingRecord &meeting);
    QFuture<std::optional<MeetingRecord>> meetingByCode(const QString &code);
    QFuture<std::optional<MeetingRecord>> meetingById(const QString &meetingId);
    QFuture<bool> leaveMeetingChat(ConversationId conversation,UserId user);
    void setMeetingScope(quint16 port) { m_meetingScope = int(port)+1; }
    QFuture<bool> clearTemporaryMeetings();
    QFuture<bool>                         closeMeeting(const QString &meetingId);

private:
    template <typename T>
    QFuture<T> post(std::function<T()> job);

    bool openDatabase();
    bool migrate();
    bool m_initialized=false;
    QString m_schemaStatus;
    void closeDatabase();

    bool m_tryPostgres=false;
    DatabaseSettings m_database;
    QString m_databasePath;
    QString m_connectionName;
    int m_meetingScope = 1; // Zero belongs to historical meetings from before schema 20.
    QThread m_thread;
    QObject *m_worker = nullptr;     // lives in m_thread; jobs are queued to it
};

} // namespace qm
