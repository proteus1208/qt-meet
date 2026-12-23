#include "ChatService.h"

#include "common/EnvelopeFactory.h"
#include "common/Logger.h"
#include "net/SessionRegistry.h"
#include "storage/StorageManager.h"

namespace qm {

namespace {

proto::ChatEvt toEvt(const MessageRecord &message, const std::optional<FileRecord> &file)
{
    proto::ChatEvt evt;
    evt.set_message_id(message.id);
    evt.set_seen(message.seen);
    evt.set_pinned(message.pinned);
    evt.set_deleted(message.deleted);
    evt.set_reply_to_id(message.replyTo);
    evt.set_reply_preview(message.replyPreview.toStdString());
    evt.set_conversation_id(message.conversationId);
    evt.set_from_user_id(message.fromUser);
    evt.set_client_msg_id(message.clientMsgId.toStdString());
    evt.set_text(message.text.toStdString());
    evt.set_timestamp_ms(message.timestampMs);
    if (file && !file->fileId.isEmpty()) {
        auto *att = evt.mutable_attachment();
        att->set_file_id(file->fileId.toStdString());
        att->set_name(file->name.toStdString());
        att->set_size(file->size);
        att->set_mime(file->mime.toStdString());
    }
    return evt;
}

} // namespace

ChatService::ChatService(StorageManager *storage, SessionRegistry *sessions)
    : m_storage(storage)
    , m_sessions(sessions)
{
}

void ChatService::handle(const RequestContext &context, const proto::Envelope &envelope)
{
    switch (envelope.body_case()) {
    case proto::Envelope::kChatAction: {
        using Action = proto::ChatAction;
        const auto &a = envelope.chat_action();
        const auto id = a.conversation_id();
        const auto members = m_storage->members(id).result();
        if (!context.user || !members.contains(context.user)) return;
        StorageManager::Change change{};
        bool ephemeral = false;
        switch (a.kind()) {
        case Action::TYPING: case Action::STOP_TYPING: ephemeral = true; break;
        case Action::READ: change = StorageManager::MarkRead; break;
        case Action::PIN: change = StorageManager::Pin; break;
        case Action::UNPIN: change = StorageManager::Unpin; break;
        case Action::DELETE_MESSAGE: change = StorageManager::Delete; break;
        default: return;
        }
        if (!ephemeral && !m_storage->changeMessage(id, a.message_id(), context.user, change).result()) {
            if (change != StorageManager::MarkRead)
                m_sessions->sendToConn(context.conn, EnvelopeFactory::error(envelope, proto::ERR_FORBIDDEN,
                    QStringLiteral("Message unavailable or action not allowed")));
            return;
        }
        auto event = EnvelopeFactory::event();
        auto *out = event.mutable_chat_action();
        out->set_kind(a.kind());
        out->set_conversation_id(id);
        out->set_message_id(a.message_id());
        out->set_actor_id(context.user);
        out->set_actor_name(m_sessions->displayName(context.user).toStdString());
        m_sessions->broadcast(members, event);
        break;
    }
    case proto::Envelope::kChatSend:
        onSend(context, envelope);
        break;
    case proto::Envelope::kChatHistoryReq:
        onHistory(context, envelope);
        break;
    default:
        break;
    }
}

void ChatService::onSend(const RequestContext &context, const proto::Envelope &envelope)
{
    const auto &req = envelope.chat_send();
    const QString text = QString::fromStdString(req.text()).trimmed();
    const QString clientMsgId = QString::fromStdString(req.client_msg_id());
    const QString fileId = req.has_attachment()
                               ? QString::fromStdString(req.attachment().file_id())
                               : QString();

    if (text.isEmpty() && fileId.isEmpty()) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_INVALID,
                                                      QStringLiteral("Empty message")));
        return;
    }

    ConversationId conversation = req.conversation_id();
    if (conversation == 0) {
        const UserId peer = req.to_user_id();
        if (peer == 0 || peer == context.user) {
            m_sessions->sendToConn(context.conn,
                                   EnvelopeFactory::error(envelope, proto::ERR_INVALID,
                                                          QStringLiteral("Missing peer")));
            return;
        }
        conversation = m_storage->directConversation(context.user, peer).result();
        if (conversation == 0) {
            m_sessions->sendToConn(context.conn,
                                   EnvelopeFactory::error(envelope, proto::ERR_INTERNAL,
                                                          QStringLiteral("Cannot open conversation")));
            return;
        }
    } else if (!m_storage->isMember(conversation, context.user).result()) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_FORBIDDEN,
                                                      QStringLiteral("Not a member")));
        return;
    }

    std::optional<FileRecord> file;
    if (!fileId.isEmpty()) {
        file = m_storage->fileById(fileId).result();
        if (!file || !file->complete || file->owner != context.user) {
            m_sessions->sendToConn(context.conn,
                                   EnvelopeFactory::error(envelope, proto::ERR_NOT_FOUND,
                                                          QStringLiteral("Attachment missing")));
            return;
        }
    }

    MessageRecord record;
    record.conversationId = conversation;
    record.fromUser = context.user;
    record.clientMsgId = clientMsgId;
    record.text = text;
    record.replyTo = req.reply_to_id();
    record.fileId = fileId;
    record = m_storage->saveMessage(record).result();
    if (record.id == 0) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_INTERNAL,
                                                      QStringLiteral("Cannot save message")));
        return;
    }

    proto::Envelope evt = EnvelopeFactory::event();
    *evt.mutable_chat_evt() = toEvt(record, file);
    evt.mutable_chat_evt()->set_from_display_name(m_sessions->displayName(context.user).toStdString());
    evt.mutable_chat_evt()->set_to_user_id(req.to_user_id());

    const QList<UserId> memberIds = m_storage->members(conversation).result();
    m_sessions->broadcast(memberIds, evt);
}

void ChatService::onHistory(const RequestContext &context, const proto::Envelope &envelope)
{
    const auto &req = envelope.chat_history_req();
    ConversationId conversation = req.conversation_id();
    if (conversation == 0) {
        const UserId peer = req.peer_user_id();
        if (peer == 0 || peer == context.user) {
            m_sessions->sendToConn(context.conn,
                                   EnvelopeFactory::error(envelope, proto::ERR_INVALID,
                                                          QStringLiteral("Missing peer")));
            return;
        }
        conversation = m_storage->directConversation(context.user, peer).result();
        if (conversation == 0) {
            m_sessions->sendToConn(context.conn,
                                   EnvelopeFactory::error(envelope, proto::ERR_INTERNAL,
                                                          QStringLiteral("Cannot open conversation")));
            return;
        }
    } else if (!m_storage->isMember(conversation, context.user).result()) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_FORBIDDEN,
                                                      QStringLiteral("Not a member")));
        return;
    }

    const int limit = req.limit() == 0 ? 50 : int(qBound(1u, req.limit(), 100u));
    const QList<MessageRecord> rows =
        m_storage->history(conversation, req.before_message_id(), limit + 1).result();

    // history() returns oldest-first among the newest (limit+1) rows; drop the extra oldest.
    const bool hasMore = rows.size() > limit;
    const QList<MessageRecord> page = hasMore ? rows.mid(1) : rows;

    proto::Envelope reply = EnvelopeFactory::reply(envelope);
    auto *res = reply.mutable_chat_history_res();
    res->set_conversation_id(conversation);
    res->set_has_more(hasMore);

    for (const MessageRecord &message : page) {
        std::optional<FileRecord> file;
        if (!message.fileId.isEmpty())
            file = m_storage->fileById(message.fileId).result();
        *res->add_messages() = toEvt(message, file);
    }

    m_sessions->sendToConn(context.conn, reply);
}

} // namespace qm
