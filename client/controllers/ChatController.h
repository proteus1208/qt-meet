#pragma once
#include <QColor>

#include <QAbstractItemModel>
#include <QDeadlineTimer>
#include <QObject>
#include <QPointer>
#include <QUrl>

#include "common/Ids.h"
#include "core/LocalStore.h"
#include "messages.pb.h"

class QTimer;
class QAudioSource;
class QIODevice;

namespace qm {

class VoiceWriter;
class ChatModel;
class ConversationModel;
class FileTransfer;
class NetworkClient;
class SessionController;
class TransferModel;
class UserListModel;

/// Aim: user search, conversations and messaging for QML, including file attachments.
class ChatController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap outbox READ outbox NOTIFY outboxChanged)
    Q_PROPERTY(bool recording READ recording NOTIFY voiceChanged)
    Q_PROPERTY(QUrl voicePreview READ voicePreview NOTIFY voiceChanged)
    Q_PROPERTY(QVariantList voiceLevels READ voiceLevels NOTIFY voiceChanged)
    Q_PROPERTY(int voiceDuration READ voiceDuration NOTIFY voiceChanged)
    Q_PROPERTY(QVariantMap contacts READ contacts NOTIFY personalChanged)
    Q_PROPERTY(QVariantList messagePins READ messagePins NOTIFY messagePinsChanged)
    Q_PROPERTY(QStringList important READ important NOTIFY personalChanged)
    Q_PROPERTY(QStringList mentioned READ mentioned NOTIFY unreadChanged)
    Q_PROPERTY(QVariantMap huddles READ huddles NOTIFY huddlesChanged)
    Q_PROPERTY(QStringList pins READ pins NOTIFY personalChanged)
    Q_PROPERTY(QStringList blocked READ blocked NOTIFY personalChanged)
    Q_PROPERTY(QString birthday READ birthday NOTIFY personalChanged)
    Q_PROPERTY(bool hasNewer READ hasNewer NOTIFY activeConversationChanged)
    Q_PROPERTY(QString matchTerm READ matchTerm NOTIFY activeConversationChanged)
    Q_PROPERTY(qint64 searchAnchor READ searchAnchor NOTIFY activeConversationChanged)
    Q_PROPERTY(QVariantList spaces READ spaces NOTIFY spacesChanged)
    Q_PROPERTY(QAbstractItemModel *searchResults READ searchResults CONSTANT)
    Q_PROPERTY(QAbstractItemModel *conversations READ conversations CONSTANT)
    Q_PROPERTY(QAbstractItemModel *messages READ messages CONSTANT)
    Q_PROPERTY(QAbstractItemModel *transfers READ transfers CONSTANT)
    Q_PROPERTY(qint64 activePeerId READ activePeerId NOTIFY activeConversationChanged)
    Q_PROPERTY(qint64 activeConversationId READ activeConversationId NOTIFY activeConversationChanged)
    Q_PROPERTY(QString activePeerName READ activePeerName NOTIFY activeConversationChanged)
    Q_PROPERTY(int activePeerPresence READ activePeerPresence NOTIFY activePeerPresenceChanged)
    Q_PROPERTY(bool hasMoreMessages READ hasMoreMessages NOTIFY hasMoreMessagesChanged)
    Q_PROPERTY(int activeUnread READ activeUnread NOTIFY unreadChanged)
    Q_PROPERTY(QObject *visibleThread READ visibleThread WRITE setVisibleThread NOTIFY visibleThreadChanged)
    Q_PROPERTY(QVariantMap typingByRoom READ typingByRoom NOTIFY typingChanged)
    Q_PROPERTY(QVariantMap presenceTimes READ presenceTimes NOTIFY presenceTimesChanged)
    Q_PROPERTY(QString typingName READ typingName NOTIFY typingChanged)
    Q_PROPERTY(QVariantList mentions READ mentions NOTIFY mentionsChanged)
    Q_PROPERTY(bool canRead READ canRead NOTIFY activeConversationChanged)
    Q_PROPERTY(QVariantMap activeSpace READ activeSpace NOTIFY activeConversationChanged)
    Q_PROPERTY(bool canSend READ canSend NOTIFY activeConversationChanged)

public:
    ChatController(NetworkClient *network, SessionController *session, FileTransfer *files,
                   UserListModel *searchResults, ConversationModel *conversations,
                   ChatModel *messages, TransferModel *transfers, QObject *parent = nullptr);

    QAbstractItemModel *searchResults() const;
    QAbstractItemModel *conversations() const;
    Q_INVOKABLE QAbstractItemModel *folderChats(const QVariantList &ids);
    QAbstractItemModel *messages() const;
    QAbstractItemModel *transfers() const;
    qint64              activePeerId() const;
    qint64              activeConversationId() const;
    QString             activePeerName() const;
    int                 activePeerPresence() const;
    bool                hasMoreMessages() const;
    bool                canRead() const;
    bool                canSend() const;
    QVariantMap activeSpace() const { return space(m_activeConversation); }

    int activeUnread() const;
    QObject *visibleThread() const { return m_thread; }
    void setVisibleThread(QObject *thread);
    QVariantMap contacts() const { return m_contacts; }
    QStringList important() const { return m_important; }
    QStringList mentioned() const { return m_mentioned; }
    QVariantMap huddles() const { return m_huddles; }
    Q_INVOKABLE void toggleImportant(const QString &key);
    Q_INVOKABLE int roomUnread(qint64 id) const;
    Q_INVOKABLE void resolveMention(const QString &name);
    QStringList pins() const { return m_pins; }
    QStringList blocked() const { return m_blocked; }
    QString birthday() const { return m_birthday; }
    Q_INVOKABLE bool saveContact(qint64 peer, const QVariantMap &details);
    QVariantList messagePins() const { return m_messagePins; }
    Q_INVOKABLE void moveMessagePin(int from,int to);
    Q_INVOKABLE void browseHistory(qint64 root = 0, qint64 before = 0);
    Q_INVOKABLE void visitPin(qint64 id);
    Q_INVOKABLE void movePin(qint64 conversation, int position);
    Q_INVOKABLE void personal(const QString &action, qint64 peer = 0, bool both = false, const QString &date = {});
    bool recording() const { return bool(m_writer); }
    int voiceDuration() const;
    QUrl voicePreview() const { return m_voiceReady ? m_voiceDraft : QUrl(); }
    QVariantList voiceLevels() const;
    Q_INVOKABLE void startVoice();
    Q_INVOKABLE void stopVoice();
    Q_INVOKABLE void finishVoice(bool send);
    Q_INVOKABLE QUrl pasteImage();
    Q_INVOKABLE void discardDraft(const QUrl &url);
    Q_INVOKABLE QUrl attachmentUrl(const QString &id) const;
    Q_INVOKABLE QUrl voiceNote(const QString &id);
    Q_INVOKABLE QUrl videoPoster(const QString &id);
    Q_INVOKABLE QUrl preview(const QString &id);
    Q_INVOKABLE QVariantList shared(const QString &kind, int limit) const;
    Q_INVOKABLE void clearFinished();
    Q_INVOKABLE void cancelTransfer(const QString &id);
    Q_INVOKABLE QString nameForUser(qint64 id) const;
    Q_INVOKABLE QVariantList matchingChats(const QString &term,bool channelsOnly) const;
    Q_INVOKABLE void searchMessages(const QString &term,qint64 room,bool mine,qint64 before=0);
    Q_INVOKABLE void cancelSearch() { ++m_chatSearch; }
    Q_INVOKABLE void openMatch(const QVariantMap &hit);
    Q_INVOKABLE void returnToLatest();
    bool hasNewer() const { return m_hasNewer; }
    QString matchTerm() const { return m_matchTerm; }
    Q_INVOKABLE void loadNewer();
    qint64 searchAnchor() const { return qint64(m_searchAnchor); }
    Q_INVOKABLE void searchUsers(const QString &query);
    Q_INVOKABLE void openConversationWith(qint64 userId, const QString &displayName);
    /// Group / meeting chat by conversation id (peer may be 0).
    Q_INVOKABLE void openConversation(qint64 conversationId, const QString &title);
    QString typingName() const;
    QVariantMap typingByRoom() const;
    QVariantMap presenceTimes() const { return m_presenceTimes; }
    QVariantList mentions() const { return m_mentions; }
    Q_INVOKABLE void findMentions(const QString &query);
    Q_INVOKABLE void setTyping(bool active);
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE void styleComposer(QObject *document,const QVariantList &tiles,const QColor &link);
    Q_INVOKABLE QObject *createPanel(QObject *window);
    Q_INVOKABLE void react(qint64 id, const QString &emoji);
    Q_INVOKABLE void pinMessage(qint64 id, bool pinned);
    Q_INVOKABLE bool editMessage(qint64 id,const QString &text);
    Q_INVOKABLE void deleteMessage(qint64 id);
    QVariantMap outbox() const;
    Q_INVOKABLE void retryMessage(const QString &id);
    Q_INVOKABLE void discardFailed(const QString &id);
    Q_INVOKABLE void sendText(const QString &text, qint64 replyId = 0);
    Q_INVOKABLE void sendFile(const QUrl &localFile);
    Q_INVOKABLE void loadMore();
    Q_INVOKABLE void downloadNotice(const QString &asset,const QString &name);
    Q_INVOKABLE void downloadAttachment(const QString &fileId, const QString &name);

    QVariantList spaces() const { return m_spaces; }
    Q_INVOKABLE void spacePhoto(qint64 id, const QUrl &file);
    Q_INVOKABLE void spaceAction(const QString &action, qint64 id = 0, qint64 target = 0,
                                 const QString &title = {}, bool channel = false, const QString &handle = {}, bool hidden=false,
                                 const QStringList &invitees={}, qint64 parentGroup=0);
    Q_INVOKABLE int checkIdentity(const QString &title,const QString &handle,qint64 id,bool multi);
    Q_INVOKABLE int findInvitees(const QString &query);

Q_SIGNALS:
    void outboxChanged();
    void voiceChanged();
    void huddlesChanged();
    void mentionFound(qint64 user,const QString &name,int presence);
    void personalChanged();
    void messagePinsChanged();
    void spacesChanged();
    void spaceError(const QString &message);
    void spaceSaved(const QString &action);
    void spaceCreated(qint64 id);
    void identityChecked(int ticket, const QString &problem);
    void inviteesFound(int ticket, const QVariantList &rows);
    void errorOccurred(const QString &reason);
    void historyReady();
    void calendarReady(QVariantMap dates);
    void threadReady(qint64 root, QVariantList messages, bool more, qint64 before);
    void threadChanged();
    void pinnedHere(qint64 id);
    void searchInvalidated();
    void matchesReady(const QVariantList &hits,qint64 next,const QString &error);
    void typingChanged();
    void presenceTimesChanged();
    void messageArrived();
    void mentionsChanged();
    void messageDeleted(qint64 id);
    void previewReady(const QString &key, const QUrl &url);
    void sharedChanged();
    void visibleThreadChanged();
    void unreadChanged();
    void downloaded(const QString &path);
    void activeConversationChanged();
    void activePeerPresenceChanged();
    void hasMoreMessagesChanged();
    void incomingMessage(const QString &fromName, const QString &text, qint64 room=0, qint64 peer=0, const QString &title={});

private:
    QAudioSource *m_capture=nullptr;
    QIODevice *m_input=nullptr;
    std::shared_ptr<VoiceWriter> m_writer;
    QUrl m_voiceDraft;
    bool m_voiceReady = false;
    int m_voiceLength = 0;
    QVariantList m_voicePeaks;
    void applyPersonal(const proto::PersonalState &state);
    QHash<ConversationId,QPair<MessageId,bool>> m_cutoffs;
    QVariantMap m_contacts;
    QStringList m_pins, m_blocked, m_important, m_mentioned;
    QVariantMap m_huddles;
    quint64 m_pulse=0;
    void receivePins(const proto::ChatHistoryRes &page,quint64 generation,QVariantList pins={});
    void requestPins(quint64 generation,MessageId before=0,QVariantList pins={});
    quint64 m_pinRequest=0;
    QVariantList m_messagePins;
    QString m_birthday;
    QVariantMap space(ConversationId id) const;
    int m_lookupTicket=0;
    void sendSpaceRequest(const proto::Envelope &env);
    void updateSpaces(const proto::SpaceList &list);
    QTimer *m_refreshSpaces = nullptr;
    QVariantList m_spaces;
    quint64 m_spaceSession = 0;
    void releaseMeetingTransfers(ConversationId room);
    LocalStore *previewStore();
    LocalStore *m_roomPreviews = nullptr;
    ChatController *m_primary = nullptr;
    void openHistory(ConversationId conversation, const QString &title,MessageId anchor=0);
    MessageId m_searchAnchor=0;
    quint64 m_chatSearch=0;
    void requestHistory(MessageId before,MessageId after=0);
    bool m_hasNewer=false;
    QString m_matchTerm;
    void onEvent(const proto::Envelope &envelope);
    void onChatEvent(const proto::ChatEvt &message);
    void onPresence(const proto::PresenceEvt &presence);
    void sendSearch();
    void action(proto::ChatAction::Kind kind, MessageId id = 0, const QString &reaction = {});
    void markRead(ConversationId id);
    void acknowledge();
    void stopTyping(ConversationId room,UserId user);
    void enforcePinLimit();
    struct Typist { QString name; QDeadlineTimer deadline; };
    QHash<ConversationId,QHash<UserId,Typist>> m_typists;
    bool m_sentTyping=false;
    QVariantMap m_presenceTimes;
    QTimer *m_typingTimeout = nullptr;
    QTimer *m_typingThrottle = nullptr;
    quint64 m_mentionRequest = 0;
    QVariantList m_mentions;

    NetworkClient     *m_network = nullptr;
    SessionController *m_session = nullptr;
    FileTransfer      *m_files = nullptr;
    UserListModel     *m_searchResults = nullptr;
    ConversationModel *m_conversations = nullptr;
    ChatModel         *m_messages = nullptr;
    TransferModel     *m_transfers = nullptr;
    QPointer<QObject> m_thread;
    UserId             m_activePeer = 0;
    QString            m_activePeerName;
    proto::Presence    m_activePeerPresence = proto::PRESENCE_OFFLINE;
    ConversationId     m_activeConversation = 0;

    void enqueue(proto::ChatSend send);
    void sendPending();
    void showPending();
    void confirmed(const proto::ChatEvt &message);
    void removePending(const QString &id);
    QTimer *m_resend=nullptr;
    QList<QueuedMessage> m_outgoing;
    QHash<UserId, QString> m_names;
    QHash<UserId, proto::Presence> m_presence;
    QHash<ConversationId, QString> m_meetings;
    quint64 m_historyRequest = 0;
    quint64 m_browseRequest = 0;
    bool m_newsWriter = false;
    bool m_loadingHistory = false;
    QTimer            *m_searchDebounce = nullptr;
    QString            m_searchQuery;
    quint64            m_latestSearchSeq = 0;
};

} // namespace qm
