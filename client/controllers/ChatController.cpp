#include "ChatController.h"

#include <QFutureWatcher>
#include <QStandardPaths>
#include <QTimer>
#include <QClipboard>
#include <QGuiApplication>
#include <QImage>
#include "core/LocalStore.h"
#include <QUrl>

#include "common/EnvelopeFactory.h"
#include "common/Ids.h"
#include "common/Logger.h"
#include "controllers/SessionController.h"
#include "core/FileTransfer.h"
#include "core/NetworkClient.h"
#include "models/ChatModel.h"
#include "models/ConversationModel.h"
#include "models/TransferModel.h"
#include "models/UserListModel.h"

namespace qm {

ChatController::ChatController(NetworkClient *network, SessionController *session, FileTransfer *files,
                               UserListModel *searchResults, ConversationModel *conversations,
                               ChatModel *messages, TransferModel *transfers, QObject *parent)
    : QObject(parent)
    , m_network(network)
    , m_session(session)
    , m_files(files)
    , m_searchResults(searchResults)
    , m_conversations(conversations)
    , m_messages(messages)
    , m_transfers(transfers)
{
    connect(m_files->store(), &LocalStore::indexChanged, this, &ChatController::sharedChanged);
    connect(m_files->store(), &LocalStore::previewReady, this, &ChatController::previewReady);
    connect(this, &ChatController::activeConversationChanged, this, &ChatController::unreadChanged);
    connect(this, &ChatController::activeConversationChanged, this, &ChatController::sharedChanged);
    m_typingTimeout = new QTimer(this);
    m_typingTimeout->setSingleShot(true);
    connect(m_typingTimeout, &QTimer::timeout, this, &ChatController::clearTyping);
    m_typingThrottle = new QTimer(this);
    m_typingThrottle->setSingleShot(true);
    m_searchDebounce = new QTimer(this);
    m_searchDebounce->setSingleShot(true);
    m_searchDebounce->setInterval(250);
    connect(m_searchDebounce, &QTimer::timeout, this, &ChatController::sendSearch);

    connect(m_network, &NetworkClient::envelopeReceived, this, &ChatController::onEvent);
    connect(m_messages, &ChatModel::hasMoreChanged, this, &ChatController::hasMoreMessagesChanged);
    connect(m_session, &SessionController::recentChat, this, [this](const proto::RecentChat &chat) {
        const auto &peer = chat.peer();
        m_names[peer.id()] = QString::fromStdString(peer.display_name());
        m_presence[peer.id()] = peer.presence();
        m_conversations->upsertFromMessage(chat.last_message(), m_names[peer.id()], peer.id(), false);
    });
    connect(m_files, &FileTransfer::failed, this, [this](const QString &, const QString &reason) {
        Q_EMIT errorOccurred(reason);
    });
    connect(m_files, &FileTransfer::downloaded, this, [this](const QString &, const QString &path) {
        Q_EMIT downloaded(path);
    });
    connect(m_session, &SessionController::sessionChanged, this, [this] {
        if (m_session->loggedIn()) {
            m_files->store()->open(m_session->serverHost() + ":" + QString::number(m_session->serverPort()),
                                   m_session->userId());
            m_files->setHttpAccess(m_session->httpBaseUrl(), m_session->sessionToken());
            return;
        }
        m_searchDebounce->stop();
        m_latestSearchSeq = 0;
        m_names.clear();
        m_presence.clear();
        m_meetings.clear();
        m_searchResults->clear();
        m_conversations->clear();
        m_messages->clear();
        m_files->setHttpAccess({}, {});
        m_files->store()->close();
        openConversationWith(0, {});
    });

    connect(m_files, &FileTransfer::uploaded, this,
            [this](const QString &, const proto::ChatAttachment &attachment,
                   ConversationId conversation, UserId peer) {
                if (!m_session->loggedIn())
                    return;
                const QString clientMsgId = Ids::uuid();
                if ((conversation && conversation == m_activeConversation) || (peer && peer == m_activePeer))
                    m_messages->appendLocal(clientMsgId, {}, attachment);

                proto::Envelope env = EnvelopeFactory::request();
                auto *send = env.mutable_chat_send();
                send->set_conversation_id(conversation);
                send->set_to_user_id(peer);
                send->set_client_msg_id(clientMsgId.toStdString());
                *send->mutable_attachment() = attachment;
                m_network->post(env);
            });
}

QAbstractItemModel *ChatController::searchResults() const
{
    return m_searchResults;
}

QAbstractItemModel *ChatController::conversations() const
{
    return m_conversations;
}

QAbstractItemModel *ChatController::messages() const
{
    return m_messages;
}

QAbstractItemModel *ChatController::transfers() const
{
    return m_transfers;
}

qint64 ChatController::activePeerId() const
{
    return qint64(m_activePeer);
}

qint64 ChatController::activeConversationId() const
{
    return qint64(m_activeConversation);
}

QString ChatController::activePeerName() const
{
    return m_activePeerName;
}

int ChatController::activePeerPresence() const
{
    return int(m_activePeerPresence);
}

bool ChatController::hasMoreMessages() const
{
    return m_messages && m_messages->hasMore();
}

bool ChatController::canSend() const
{
    return m_session && m_session->loggedIn()
           && (m_activeConversation != 0 || m_activePeer != 0);
}

int ChatController::activeUnread() const
{
    return m_conversations->unread(m_activeConversation);
}

void ChatController::setVisibleThread(QObject *thread)
{
    if (thread == m_thread) return;
    if (!thread) setTyping(false);
    m_thread = thread;
    acknowledge();
    if (m_thread) m_conversations->markRead(m_activeConversation);
    Q_EMIT visibleThreadChanged();
    Q_EMIT unreadChanged();
}

QUrl ChatController::pasteImage()
{
    if (!canSend()) return {};
    const auto image = QGuiApplication::clipboard()->image();
    if (image.isNull()) return {};
    const auto url = m_files->store()->stage(image);
    if (url.isEmpty()) Q_EMIT errorOccurred(tr("Unable to prepare the pasted image."));
    return url;
}

void ChatController::discardDraft(const QUrl &url) { m_files->store()->discard(url); }

QUrl ChatController::attachmentUrl(const QString &id) const { return m_files->attachmentUrl(id); }

QUrl ChatController::preview(const QString &id)
{
    return m_files->store()->preview(id, attachmentUrl(id));
}

QVariantList ChatController::shared(const QString &kind, int limit) const
{
    return m_files->store()->shared(m_activeConversation, kind, limit);
}

void ChatController::clearFinished()
{
    m_transfers->removeFinished();
}

void ChatController::cancelTransfer(const QString &id)
{
    m_files->cancel(id);
}

QString ChatController::nameForUser(qint64 id) const
{
    return m_names.value(UserId(id), tr("User %1").arg(id));
}

void ChatController::searchUsers(const QString &query)
{
    m_latestSearchSeq = 0;
    m_searchQuery = query.trimmed();
    m_searchDebounce->start();
}

void ChatController::sendSearch()
{
    if (!m_session->loggedIn())
        return;

    proto::Envelope env = EnvelopeFactory::request();
    if (env.seq() == 0)
        env.set_seq(EnvelopeFactory::nextSeq());
    auto *req = env.mutable_user_search_req();
    req->set_query(m_searchQuery.toStdString());
    req->set_limit(50);

    const quint64 seq = env.seq();
    m_latestSearchSeq = seq;

    auto *watcher = new QFutureWatcher<proto::Envelope>(this);
    connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this, [this, watcher, seq] {
        watcher->deleteLater();
        if (seq != m_latestSearchSeq)
            return;

        proto::Envelope reply;
        try {
            reply = watcher->result();
        } catch (const std::exception &ex) {
            Q_EMIT errorOccurred(QString::fromUtf8(ex.what()));
            return;
        }
        if (!reply.has_user_search_res())
            return;

        QList<proto::UserInfo> users;
        users.reserve(reply.user_search_res().users_size());
        for (const proto::UserInfo &user : reply.user_search_res().users()) {
            m_names[user.id()] = QString::fromStdString(user.display_name());
            m_presence[user.id()] = user.presence();
            if (m_activePeer == user.id() && m_activePeerPresence != user.presence()) {
                m_activePeerPresence = user.presence();
                Q_EMIT activePeerPresenceChanged();
            }
            users.append(user);
        }
        m_searchResults->setUsers(users);
    });
    watcher->setFuture(m_network->request(env));
}

void ChatController::openConversationWith(qint64 userId, const QString &displayName)
{
    m_activePeer = UserId(userId);
    if (m_activePeer)
        m_names[m_activePeer] = displayName;
    m_activePeerPresence = m_presence.value(m_activePeer, proto::PRESENCE_OFFLINE);
    openHistory(0, displayName);
}

void ChatController::openConversation(qint64 conversationId, const QString &title)
{
    m_activePeer = 0;
    m_activePeerPresence = proto::PRESENCE_OFFLINE;
    const QString name = title.trimmed().isEmpty() ? tr("Meeting chat") : title.trimmed();
    m_meetings[conversationId] = name;
    openHistory(ConversationId(conversationId), name);
}

void ChatController::openHistory(ConversationId conversation, const QString &title)
{
    setTyping(false);
    clearTyping();
    ++m_mentionRequest;
    m_mentions.clear();
    Q_EMIT mentionsChanged();
    ++m_historyRequest;
    m_activePeerName = title;
    m_activeConversation = conversation;
    m_messages->clear();
    m_messages->setContext(m_activeConversation, m_session->userId());
    Q_EMIT activeConversationChanged();
    Q_EMIT activePeerPresenceChanged();
    if (canSend())
        requestHistory(0);
}

void ChatController::findMentions(const QString &query)
{
    const auto token = ++m_mentionRequest;
    m_mentions.clear();
    Q_EMIT mentionsChanged();
    if (!canSend()) return;
    auto env = EnvelopeFactory::request();
    env.mutable_user_search_req()->set_query(query.toStdString());
    env.mutable_user_search_req()->set_limit(10);
    auto *watcher = new QFutureWatcher<proto::Envelope>(this);
    connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this, [this, watcher, token] {
        watcher->deleteLater();
        if (token != m_mentionRequest || watcher->isCanceled()) return;
        try {
            const auto reply = watcher->result();
            for (const auto &user : reply.user_search_res().users())
                m_mentions.append(QVariantMap{{"name", QString::fromStdString(user.display_name())},
                                             {"username", QString::fromStdString(user.username())}});
            Q_EMIT mentionsChanged();
        } catch (const std::exception &) { /* best-effort completion */ }
    });
    watcher->setFuture(m_network->request(env));
}

void ChatController::copyText(const QString &text)
{
    QGuiApplication::clipboard()->setText(text);
}

void ChatController::action(proto::ChatAction::Kind kind, MessageId id)
{
    if (!m_activeConversation || !m_session->loggedIn()) return;
    auto env = EnvelopeFactory::request();
    auto *a = env.mutable_chat_action();
    a->set_conversation_id(m_activeConversation);
    a->set_kind(kind);
    a->set_message_id(id);
    m_network->post(env);
}

void ChatController::acknowledge()
{
    if (m_thread) {
        const auto id = m_messages->newestIncoming();
        if (id) action(proto::ChatAction::READ, id);
    }
}

void ChatController::pinMessage(qint64 id, bool pin)
{
    action(pin ? proto::ChatAction::PIN : proto::ChatAction::UNPIN, id);
}

void ChatController::deleteMessage(qint64 id)
{
    action(proto::ChatAction::DELETE_MESSAGE, id);
}

void ChatController::clearTyping()
{
    m_typingTimeout->stop();
    m_typist = 0;
    m_typingName.clear();
    Q_EMIT typingChanged();
}

void ChatController::setTyping(bool active)
{
    if (active && !m_typingThrottle->isActive() && m_activeConversation) {
        action(proto::ChatAction::TYPING);
        m_typingThrottle->start(1500);
    } else if (!active && m_typingThrottle->isActive()) {
        action(proto::ChatAction::STOP_TYPING);
        m_typingThrottle->stop();
    }
}

void ChatController::sendText(const QString &text, qint64 replyId)
{
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty() || !canSend())
        return;

    const QString clientMsgId = Ids::uuid();
    m_messages->appendLocal(clientMsgId, trimmed, {});

    proto::Envelope env = EnvelopeFactory::request();
    auto *send = env.mutable_chat_send();
    send->set_conversation_id(m_activeConversation);
    send->set_to_user_id(m_activePeer);
    send->set_client_msg_id(clientMsgId.toStdString());
    send->set_text(trimmed.toStdString());
    if (replyId > 0) send->set_reply_to_id(replyId);
    setTyping(false);
    m_network->post(env);
}

void ChatController::sendFile(const QUrl &localFile)
{
    if (!canSend())
        return;
    const QString path = localFile.isLocalFile() ? localFile.toLocalFile() : localFile.toString();
    if (path.isEmpty())
        return;
    m_files->upload(path, m_activeConversation, m_activePeer);
}

void ChatController::loadMore()
{
    if (!canSend() || !m_messages->hasMore())
        return;

    requestHistory(m_messages->oldestMessageId());
}

void ChatController::requestHistory(MessageId before)
{
    proto::Envelope env = EnvelopeFactory::request();
    auto *req = env.mutable_chat_history_req();
    req->set_conversation_id(m_activeConversation);
    req->set_peer_user_id(m_activePeer);
    req->set_before_message_id(before);
    req->set_limit(50);

    auto *watcher = new QFutureWatcher<proto::Envelope>(this);
    connect(watcher, &QFutureWatcher<proto::Envelope>::finished, this,
            [this, watcher, request = ++m_historyRequest, before] {
        watcher->deleteLater();
        if (request != m_historyRequest)
            return;
        try {
            const auto reply = watcher->result();
            if (!reply.has_chat_history_res()) {
                Q_EMIT errorOccurred(tr("Could not load the conversation."));
                return;
            }
            const auto &res = reply.chat_history_res();
            m_activeConversation = res.conversation_id();
            m_messages->setContext(m_activeConversation, m_session->userId());
            QList<proto::ChatEvt> messages;
            for (const auto &message : res.messages())
                messages.append(message);
            m_files->store()->index(messages);
            m_messages->prependHistory(messages, res.has_more());
            if (m_thread) {
                m_conversations->markRead(m_activeConversation);
                if (!before) acknowledge();
                Q_EMIT unreadChanged();
            }
            if (!before) {
                Q_EMIT activeConversationChanged();
                Q_EMIT historyReady();
            }
        } catch (const std::exception &ex) {
            Q_EMIT errorOccurred(QString::fromUtf8(ex.what()));
        }
    });
    watcher->setFuture(m_network->request(env));
}

void ChatController::downloadAttachment(const QString &fileId, const QString &name)
{
    if (fileId.isEmpty())
        return;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    m_files->download(fileId, name, dir);
}

void ChatController::onEvent(const proto::Envelope &envelope)
{
    if (!m_session->loggedIn())
        return;
    switch (envelope.body_case()) {
    case proto::Envelope::kChatAction: {
        const auto &a = envelope.chat_action();
        using A = proto::ChatAction;
        if (a.kind() == A::DELETE_MESSAGE) {
            proto::ChatEvt deleted;
            deleted.set_message_id(a.message_id());
            deleted.set_conversation_id(a.conversation_id());
            deleted.set_deleted(true);
            m_files->store()->index({deleted});
            m_conversations->deleted(a.conversation_id(), a.message_id());
        }
        if (a.conversation_id() != m_activeConversation) break;
        if (a.kind() == A::TYPING && a.actor_id() != m_session->userId()) {
            m_typist = a.actor_id();
            m_typingName = QString::fromStdString(a.actor_name());
            m_typingTimeout->start(3800);
            Q_EMIT typingChanged();
        } else if (a.kind() == A::STOP_TYPING && a.actor_id() == m_typist) {
            clearTyping();
        } else {
            m_messages->apply(a);
            if (a.kind() == A::DELETE_MESSAGE) Q_EMIT messageDeleted(a.message_id());
        }
        break;
    }
    case proto::Envelope::kPresenceEvt:
        onPresence(envelope.presence_evt());
        break;
    case proto::Envelope::kChatEvt:
        onChatEvent(envelope.chat_evt());
        break;
    default:
        break;
    }
}

void ChatController::onChatEvent(const proto::ChatEvt &message)
{
    const UserId me = m_session->userId();
    const UserId from = message.from_user_id();
    const bool fromMe = from == me;
    const ConversationId conv = message.conversation_id();

    if (!message.from_display_name().empty())
        m_names[from] = QString::fromStdString(message.from_display_name());
    const bool meeting = m_meetings.contains(conv);
    const UserId peer = meeting ? 0 : (fromMe ? message.to_user_id() : from);
    const bool inActive = conv == m_activeConversation
                          || (!m_activeConversation && m_activePeer && peer == m_activePeer);
    const QString title = inActive ? m_activePeerName
                                   : meeting ? m_meetings.value(conv) : nameForUser(qint64(peer));
    if (inActive) {
        if (m_activeConversation == 0 && conv != 0) {
            m_activeConversation = conv;
            Q_EMIT activeConversationChanged();
        }
        m_messages->setContext(m_activeConversation, me);
        m_messages->appendOrConfirm(message);
        if (from == m_typist) clearTyping();
        if (!fromMe) acknowledge();
        if (m_thread && conv != 0)
            m_conversations->markRead(conv);
    }

    m_files->store()->index({message});
    const bool unread = !fromMe && !(inActive && m_thread);
    m_conversations->upsertFromMessage(message, title, peer, unread);

    if (inActive) Q_EMIT unreadChanged();
    if (unread) {
        const auto body = message.has_attachment() ? tr("Attachment · %1").arg(
            QString::fromStdString(message.attachment().name())) : QString::fromStdString(message.text());
        Q_EMIT incomingMessage(meeting ? title + " · " + nameForUser(from) : title, body);
    }
}

void ChatController::onPresence(const proto::PresenceEvt &presence)
{
    const UserId user = presence.user_id();
    m_presence[user] = presence.presence();
    if (user != 0 && user == m_activePeer && m_activePeerPresence != presence.presence()) {
        m_activePeerPresence = presence.presence();
        Q_EMIT activePeerPresenceChanged();
    }
    if (m_searchResults->updatePresence(user, presence.presence()))
        return;

    if (presence.presence() != proto::PRESENCE_OFFLINE && user != m_session->userId()
        && m_session->loggedIn()) {
        m_searchDebounce->start();
    }
}

} // namespace qm
