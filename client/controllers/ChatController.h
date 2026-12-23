#pragma once

#include <QAbstractItemModel>
#include <QObject>
#include <QPointer>
#include <QUrl>

#include "common/Ids.h"
#include "messages.pb.h"

class QTimer;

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
    bool                canSend() const;

    int activeUnread() const;
    QObject *visibleThread() const { return m_thread; }
    void setVisibleThread(QObject *thread);
    Q_INVOKABLE QUrl pasteImage();
    Q_INVOKABLE void discardDraft(const QUrl &url);
    Q_INVOKABLE QUrl attachmentUrl(const QString &id) const;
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
    Q_INVOKABLE void pinMessage(qint64 id, bool pinned);
    Q_INVOKABLE void deleteMessage(qint64 id);
    Q_INVOKABLE void sendText(const QString &text, qint64 replyId = 0);
    Q_INVOKABLE void sendFile(const QUrl &localFile);
    Q_INVOKABLE void loadMore();
    Q_INVOKABLE void downloadAttachment(const QString &fileId, const QString &name);

Q_SIGNALS:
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
    void openHistory(ConversationId conversation, const QString &title);
    void requestHistory(MessageId before);
    void onEvent(const proto::Envelope &envelope);
    void onChatEvent(const proto::ChatEvt &message);
    void onPresence(const proto::PresenceEvt &presence);
    void sendSearch();
    void action(proto::ChatAction::Kind kind, MessageId id = 0);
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

    QHash<UserId, QString> m_names;
    QHash<UserId, proto::Presence> m_presence;
    QHash<ConversationId, QString> m_meetings;
    quint64 m_historyRequest = 0;
    QTimer            *m_searchDebounce = nullptr;
    QString            m_searchQuery;
    quint64            m_latestSearchSeq = 0;
};

} // namespace qm
