#include "ChatService.h"
#include "AuthService.h"
#include <QDateTime>
#include <QFile>
#include <QSet>
#include <QJsonDocument>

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
    evt.set_from_display_name(message.fromName.toStdString());
    evt.set_space_title(message.spaceTitle.toStdString());
    evt.set_seen(message.seen);
    evt.set_pinned(message.pinned);
    evt.set_edited(message.edited);
    evt.set_transfer_kind(message.transferKind.toStdString());
    for (auto it = message.reactions.cbegin(); it != message.reactions.cend(); ++it)
        (*evt.mutable_reactions())[it.key()] = it.value().toStdString();
    for (auto it=message.reactionNames.cbegin(); it!=message.reactionNames.cend(); ++it)
        (*evt.mutable_reaction_names())[it.key()]=it.value().toStdString();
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

MessageRecord ChatService::publish(UserId author, ConversationId room, const QString &text, const FileRecord &file, MessageId replyTo)
{
    const auto account = m_storage->userById(author).result();
    if (!account || account->service.isEmpty() || (text.isEmpty() && file.fileId.isEmpty())) return {};
    MessageRecord record;
    record.fromUser = author;
    record.replyTo = replyTo;
    record.conversationId = room;
    record.text = text;
    record.fileId = file.fileId;
    record.fromName = account->displayName;
    record = m_storage->saveMessage(record).result();
    if (!record.id) return {};
    auto event = EnvelopeFactory::event();
    *event.mutable_chat_evt() = toEvt(record,file);
    m_sessions->broadcast(m_storage->members(room).result(),event);
    return record;
}

void ChatService::handle(const RequestContext &context, const proto::Envelope &envelope)
{
    switch (envelope.body_case()) {
    case proto::Envelope::kAccountRequest: {
        if (!context.user) return;
        const auto &r=envelope.account_request();
        auto reply=EnvelopeFactory::reply(envelope);
        auto *out=reply.mutable_account_result();
        if (r.ByteSizeLong()>(r.action()==proto::AccountRequest::OVERLAY ? 300000 : r.action()==proto::AccountRequest::AVATAR ? 66048 : r.action()==proto::AccountRequest::COLLECTION ? 16384 : 512) || !proto::AccountRequest::Action_IsValid(r.action())) {
            out->set_error("Invalid account command.");
        } else if (r.action()==proto::AccountRequest::UNLOCK) {
            const auto now=QDateTime::currentMSecsSinceEpoch();
            {
                QMutexLocker guard(&m_unlockMutex);
                if (m_unlockAfter.value(context.user)>now) out->set_error("Please wait a few seconds before trying again.");
                else m_unlockAfter[context.user]=now+3000;
            }
            if (out->error().empty()) {
                const auto user=m_storage->userById(context.user).result();
                if (user && AuthService::verify(QString::fromStdString(r.unlock_password()),user->salt,user->passwordHash)) {
                    out->set_state_json(R"({"unlocked":true})");
                    QMutexLocker guard(&m_unlockMutex);
                    m_unlockAfter.remove(context.user);
                } else out->set_error("Incorrect login password.");
            }
        } else {
            QVariantMap command{{"op",QString::fromStdString(proto::AccountRequest::Action_Name(r.action()))},
                {"price",qint64(r.price())},{"quantity",r.quantity()},{"item",qint64(r.item())},{"seller",qint64(r.seller())},
                {"recipient",qint64(r.recipient())},{"photo",QByteArray::fromStdString(r.photo())},{"amount",qint64(r.amount())},{"enabled",r.enabled()},{"badge",QString::fromStdString(r.badge())},{"key",QString::fromStdString(r.request_id())}};
            if (r.action()==proto::AccountRequest::OVERLAY) {
                command["preset"]=r.overlay_id();
                command["scale"]=r.overlay_scale();
                command["x"]=r.overlay_x();
                command["y"]=r.overlay_y();
            }
            if (r.action()==proto::AccountRequest::COLLECTION)
                command["collection"]=QJsonDocument::fromJson(QByteArray::fromStdString(r.collection_json())).toVariant().toMap();
            if (r.action()==proto::AccountRequest::SEND_CREDITS && r.amount_hundredths())
                command["hundredths"]=qint64(r.amount_hundredths());
            if (r.action()==proto::AccountRequest::SEND_CREDITS && r.price()>0)
                command["expectedFee"]=qint64(r.price()-1);
            const auto state=m_storage->account(context.user,command).result();
            if (r.action()==proto::AccountRequest::COLLECTION && !state.isEmpty() && !state.contains("error")) {
                auto changed=EnvelopeFactory::event();
                changed.mutable_spaces_changed();
                m_sessions->broadcastAll(changed);
            }
            if (state.isEmpty() || state.contains("error"))
                out->set_error(state.value("error","Account unavailable.").toString().toStdString());
            else out->set_state_json(QJsonDocument::fromVariant(state).toJson(QJsonDocument::Compact).toStdString());
        }
        m_sessions->sendToConn(context.conn,reply);
        break;
    }
    case proto::Envelope::kPersonalRequest: {
        if (!context.user) return;
        using R = proto::PersonalRequest;
        const auto &req=envelope.personal_request();
        auto result=m_storage->personal(context.user,req).result();
        if (!result) {
            m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_INVALID,
                                  QStringLiteral("Cannot change these chat settings. Check the user or date.")));
            return;
        }
        auto event=EnvelopeFactory::event();
        event.mutable_personal_state()->Swap(&*result);
        m_sessions->sendTo(context.user,event);
        if (req.action()==R::BLOCK || req.action()==R::UNBLOCK) {
            auto refresh=[this](UserId viewer,UserId peer) {
                const auto stamp=m_storage->lastActive(viewer,{peer}).result().value(peer,-1);
                auto env=EnvelopeFactory::event();
                auto *p=env.mutable_presence_evt();
                p->set_user_id(peer);
                p->set_last_active_ms(stamp);
                p->set_presence(stamp>=0 && m_sessions->chatActive(peer) ? proto::PRESENCE_ONLINE : proto::PRESENCE_OFFLINE);
                m_sessions->sendTo(viewer,env);
            };
            refresh(context.user,req.peer());
            refresh(req.peer(),context.user);
        }
        if (req.both() && (req.action()==R::CLEAR || req.action()==R::DELETE_CHAT)) {
            auto other=m_storage->personal(req.peer()).result();
            if (other) {
                auto update=EnvelopeFactory::event();
                update.mutable_personal_state()->Swap(&*other);
                m_sessions->sendTo(req.peer(),update);
            }
        }
        break;
    }
    case proto::Envelope::kSpaceRequest: {
        if (!context.user) return;
        const auto &request = envelope.space_request();
        auto result = m_storage->spaces(context.user,request).result();
        auto reply = EnvelopeFactory::reply(envelope);
        if (!result.error().empty()) {
            m_sessions->sendToConn(context.conn, EnvelopeFactory::error(envelope,proto::ERR_FORBIDDEN,
                QString::fromStdString(result.error())));
            return;
        }
        reply.mutable_space_list()->Swap(&result);
        m_sessions->sendToConn(context.conn,reply);
        if (request.action() != proto::SpaceRequest::LIST && request.action()!=proto::SpaceRequest::CHECK_ID) {
            auto event = EnvelopeFactory::event();
            event.mutable_spaces_changed();
            m_sessions->broadcastAll(event);
        }
        break;
    }
    case proto::Envelope::kChatAction: {
        using Action = proto::ChatAction;
        const auto &a = envelope.chat_action();
        const auto id = a.conversation_id();
        const auto members = m_storage->members(id).result();
        if (!context.user || !members.contains(context.user)) return;
        if (a.kind() != Action::READ && a.kind() != Action::REACT && !m_storage->isMember(id,context.user,true).result()) {
            m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_FORBIDDEN,
                QStringLiteral("This channel is read-only.")));
            return;
        }
        StorageManager::Change change{};
        bool ephemeral = false;
        switch (a.kind()) {
        case Action::TYPING: case Action::STOP_TYPING: ephemeral = true; break;
        case Action::PIN_ORDER: {
            if (a.pin_order_size()>10000) return;
            QList<MessageId> order;
            for (const auto pin:a.pin_order()) order.append(pin);
            m_storage->savePinOrder(id,context.user,order);
            return;
        }
        case Action::READ: change = StorageManager::MarkRead; break;
        case Action::REACT: {
            static const QSet<QByteArray> allowed=[] {
                QSet<QByteArray> keys;
                QFile file(":/reactions.txt");
                if (file.open(QIODevice::ReadOnly))
                    while (!file.atEnd()) keys.insert(file.readLine().trimmed());
                return keys;
            }();
            if (!a.reaction().empty() && !allowed.contains(QByteArray::fromStdString(a.reaction()))) return;
            change = StorageManager::React;
            break;
        }
        case Action::EDIT: change=StorageManager::Edit; break;
        case Action::PIN: change = StorageManager::Pin; break;
        case Action::UNPIN: change = StorageManager::Unpin; break;
        case Action::DELETE_MESSAGE: change = StorageManager::Delete; break;
        default: return;
        }
        if (!ephemeral && !m_storage->changeMessage(id, a.message_id(), context.user, change, QString::fromStdString(a.kind()==Action::EDIT ? a.replacement_text() : a.reaction())).result()) {
            if (change != StorageManager::MarkRead)
                m_sessions->sendToConn(context.conn, EnvelopeFactory::error(envelope, proto::ERR_FORBIDDEN,
                    QStringLiteral("Message unavailable or action not allowed")));
            return;
        }
        auto event = EnvelopeFactory::event();
        auto *out = event.mutable_chat_action();
        out->set_kind(a.kind());
        if (a.kind()==Action::EDIT) out->set_replacement_text(a.replacement_text());
        if (a.kind() == Action::REACT) out->set_reaction(a.reaction());
        out->set_conversation_id(id);
        out->set_message_id(a.message_id());
        out->set_actor_id(context.user);
        out->set_actor_name(m_sessions->displayName(context.user).toStdString());
        auto recipients=members;
        if (ephemeral) {
            const auto hidden=m_storage->presenceExclusions(context.user).result();
            if (hidden.contains(0)) return;
            recipients.removeIf([&](UserId peer){return hidden.contains(peer);});
        }
        m_sessions->broadcast(recipients, event);
        break;
    }
    case proto::Envelope::kChatSend:
        onSend(context, envelope);
        break;
    case proto::Envelope::kChatSearchReq: {
        if (!context.user) return;
        const auto &request=envelope.chat_search_req();
        if (request.query().size()>512) {
            m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_INVALID,"Query too long."));
            return;
        }
        auto result=m_storage->searchMessages(context.user,request).result();
        if (!result) {
            m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_INVALID,"Search unavailable."));
            return;
        }
        auto reply=EnvelopeFactory::reply(envelope);
        reply.mutable_chat_search_res()->Swap(&*result);
        m_sessions->sendToConn(context.conn,reply);
        break;
    }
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
    }
    if (!m_storage->isMember(conversation, context.user, true).result()) {
        m_sessions->sendToConn(context.conn,
                               EnvelopeFactory::error(envelope, proto::ERR_FORBIDDEN,
                                                      QStringLiteral("You do not have permission to post here.")));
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
                                                      record.error.isEmpty() ? QStringLiteral("Cannot save message") : record.error));
        return;
    }

    const bool replay=record.replay;
    if (replay) {
        // The sender may have lost the acknowledgement. Return the current
        // visible record to that connection only, including its read state.
        const auto rows=m_storage->history(conversation,record.id+1,1,context.user).result();
        if (rows.isEmpty() || rows.first().id!=record.id) {
            m_sessions->sendToConn(context.conn,EnvelopeFactory::error(envelope,proto::ERR_NOT_FOUND,
                                   QStringLiteral("Original message is no longer available.")));
            return;
        }
        const auto title=record.spaceTitle;
        record=rows.first();
        record.spaceTitle=title;
        if (record.deleted || record.fileId!=fileId) file.reset();
    }
    proto::Envelope evt = EnvelopeFactory::event();
    *evt.mutable_chat_evt() = toEvt(record, file);
    evt.mutable_chat_evt()->set_from_display_name(m_sessions->displayName(context.user).toStdString());
    if (record.spaceTitle.isEmpty()) evt.mutable_chat_evt()->set_to_user_id(req.to_user_id());

    if (replay) { m_sessions->sendToConn(context.conn,evt); return; }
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

    proto::Envelope reply = EnvelopeFactory::reply(envelope);
    auto *res = reply.mutable_chat_history_res();
    res->set_conversation_id(conversation);
    if (req.calendar()) {
        const auto days=m_storage->messageDates(conversation,context.user,QByteArray::fromStdString(req.timezone()).left(128)).result();
        for (auto i=days.cbegin();i!=days.cend();++i) (*res->mutable_dates())[i.key().toStdString()]=i.value().toULongLong();
        m_sessions->sendToConn(context.conn,reply);
        return;
    }
    if (!req.thread_root() && (req.pins_only() || (!req.before_message_id() && !req.after_message_id()))) {
        auto pins=m_storage->pins(conversation,context.user,req.before_message_id()).result();
        if (pins.size()>100) { pins.removeLast(); res->set_more_pins(true); }
        for (const auto &pin:pins) *res->add_pins()=pin;
    }
    if (req.pins_only()) {
        m_sessions->sendToConn(context.conn,reply);
        return;
    }

    const int limit = req.limit() == 0 ? 50 : int(qBound(1u, req.limit(), 100u));
    // Bound both directions separately. Every slice applies the same membership,
    // per-user clearing and private-recipient rules in StorageManager::history.
    const auto anchor=req.around_message_id();
    const auto after=req.after_message_id();
    QList<MessageRecord> page;
    bool hasMore=false,hasNewer=false;
    if (!after) {
        const int count=anchor ? limit/2+1 : limit;
        page=m_storage->history(conversation,anchor ? anchor+1 : req.before_message_id(),count+1,context.user,false,req.thread_root()).result();
        hasMore=page.size()>count;
        if (hasMore) page.removeFirst();
    }
    if (after || anchor) {
        const int count=limit-int(page.size());
        auto later=m_storage->history(conversation,after ? after : anchor,count+1,context.user,true,req.thread_root()).result();
        hasNewer=later.size()>count;
        if (hasNewer) later.removeLast();
        page.append(later);
    }

    res->set_has_more(hasMore);
    res->set_has_newer(hasNewer);

    for (const MessageRecord &message : page) {
        std::optional<FileRecord> file;
        if (!message.fileId.isEmpty())
            file = m_storage->fileById(message.fileId).result();
        *res->add_messages() = toEvt(message, file);
    }

    m_sessions->sendToConn(context.conn, reply);
}

} // namespace qm
