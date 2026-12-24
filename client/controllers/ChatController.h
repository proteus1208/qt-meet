#pragma once

#include <QAbstractItemModel>
#include <QObject>
#include <QPointer>
#include <QUrl>

#include "common/Ids.h"
#include "messages.pb.h"

class QTimer;
class QMediaCaptureSession;
class QMediaRecorder;

namespace qm {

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
    Q_PROPERTY(bool recording READ recording NOTIFY voiceChanged)
    Q_PROPERTY(int voiceDuration READ voiceDuration NOTIFY voiceChanged)
    Q_PROPERTY(QVariantMap contacts READ contacts NOTIFY personalChanged)
    Q_PROPERTY(QStringList pins READ pins NOTIFY personalChanged)
    Q_PROPERTY(QStringList blocked READ blocked NOTIFY personalChanged)
    Q_PROPERTY(QString birthday READ birthday NOTIFY personalChanged)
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
    QStringList pins() const { return m_pins; }
    QStringList blocked() const { return m_blocked; }
    QString birthday() const { return m_birthday; }
    Q_INVOKABLE bool saveContact(qint64 peer, const QVariantMap &details);
    Q_INVOKABLE void movePin(qint64 conversation, int position);
    Q_INVOKABLE void personal(const QString &action, qint64 peer = 0, bool both = false, const QString &date = {});
    bool recording() const { return m_capture!=nullptr; }
    int voiceDuration() const;
    Q_INVOKABLE void startVoice();
    Q_INVOKABLE void finishVoice(bool send);
    Q_INVOKABLE QUrl pasteImage();
    Q_INVOKABLE void discardDraft(const QUrl &url);
    Q_INVOKABLE QUrl attachmentUrl(const QString &id) const;
    Q_INVOKABLE QUrl videoPoster(const QString &id);
    Q_INVOKABLE QUrl preview(const QString &id);
    Q_INVOKABLE QVariantList shared(const QString &kind, int limit) const;
    Q_INVOKABLE void clearFinished();
    Q_INVOKABLE void cancelTransfer(const QString &id);
    Q_INVOKABLE QString nameForUser(qint64 id) const;
    Q_INVOKABLE void searchUsers(const QString &query);
    Q_INVOKABLE void openConversationWith(qint64 userId, const QString &displayName);
    /// Group / meeting chat by conversation id (peer may be 0).
    Q_INVOKABLE void openConversation(qint64 conversationId, const QString &title);
    QString typingName() const { return m_typingName; }
    QVariantList mentions() const { return m_mentions; }
    Q_INVOKABLE void findMentions(const QString &query);
    Q_INVOKABLE void setTyping(bool active);
    Q_INVOKABLE void copyText(const QString &text);
    Q_INVOKABLE QObject *createPanel(QObject *window);
    Q_INVOKABLE void react(qint64 id, const QString &emoji);
    Q_INVOKABLE void pinMessage(qint64 id, bool pinned);
    Q_INVOKABLE void deleteMessage(qint64 id);
    Q_INVOKABLE void sendText(const QString &text, qint64 replyId = 0);
    Q_INVOKABLE void sendFile(const QUrl &localFile);
    Q_INVOKABLE void loadMore();
    Q_INVOKABLE void downloadAttachment(const QString &fileId, const QString &name);

    QVariantList spaces() const { return m_spaces; }
    Q_INVOKABLE void spacePhoto(qint64 id, const QUrl &file);
    Q_INVOKABLE void spaceAction(const QString &action, qint64 id = 0, qint64 target = 0,
                                 const QString &title = {}, bool channel = false);

Q_SIGNALS:
    void voiceChanged();
    void personalChanged();
    void spacesChanged();
    void spaceError(const QString &message);
    void spaceCreated(qint64 id);
    void errorOccurred(const QString &reason);
    void historyReady();
    void typingChanged();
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
    void incomingMessage(const QString &fromName, const QString &text);

private:
    QMediaCaptureSession *m_capture=nullptr;
    QMediaRecorder *m_recorder=nullptr;
    QUrl m_voiceDraft;
    bool m_sendVoice=false;
    void releaseVoice();
    void applyPersonal(const proto::PersonalState &state);
    QHash<ConversationId,QPair<MessageId,bool>> m_cutoffs;
    QVariantMap m_contacts;
    QStringList m_pins, m_blocked;
    QString m_birthday;
    QVariantMap space(ConversationId id) const;
    void sendSpaceRequest(const proto::Envelope &env);
    void updateSpaces(const proto::SpaceList &list);
    QTimer *m_refreshSpaces = nullptr;
    QVariantList m_spaces;
    quint64 m_spaceSession = 0;
    ChatController *m_primary = nullptr;
    void openHistory(ConversationId conversation, const QString &title);
    void requestHistory(MessageId before);
    void onEvent(const proto::Envelope &envelope);
    void onChatEvent(const proto::ChatEvt &message);
    void onPresence(const proto::PresenceEvt &presence);
    void sendSearch();
    void action(proto::ChatAction::Kind kind, MessageId id = 0, const QString &reaction = {});
    void acknowledge();
    void clearTyping();
    QString m_typingName;
    UserId m_typist = 0;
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

    QHash<quint64,QString> m_outgoing;
    QHash<UserId, QString> m_names;
    QHash<UserId, proto::Presence> m_presence;
    QHash<ConversationId, QString> m_meetings;
    quint64 m_historyRequest = 0;
    QTimer            *m_searchDebounce = nullptr;
    QString            m_searchQuery;
    quint64            m_latestSearchSeq = 0;
};

} // namespace qm
