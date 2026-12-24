#include "ChatModel.h"

#include <QDateTime>

namespace qm {

ChatModel::ChatModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int ChatModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_items.size());
}

QVariant ChatModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};

    const Item &item = m_items.at(index.row());
    const proto::ChatEvt &message = item.message;
    switch (role) {
    case MyReactionRole: {
        auto it = message.reactions().find(m_me);
        return it == message.reactions().end() ? QString{} : QString::fromStdString(it->second);
    }
    case ReactionsRole: {
        QMap<QString,QMap<quint64,QString>> people;
        for (const auto &r : message.reactions()) {
            const auto name=message.reaction_names().find(r.first);
            people[QString::fromStdString(r.second)][r.first] =
                name==message.reaction_names().end() ? tr("User %1").arg(r.first) : QString::fromStdString(name->second);
        }
        QVariantList groups;
        for (auto it=people.cbegin(); it!=people.cend(); ++it) {
            QVariantList users;
            for (auto p=it->cbegin(); p!=it->cend(); ++p)
                users << QVariantMap{{"id",qint64(p.key())},{"name",p.value()}};
            groups << QVariantMap{{"emoji",it.key()},{"count",int(users.size())},{"users",users}};
        }
        return groups;
    }
    case SeenRole: return message.seen();
    case ReplyIdRole: return qint64(message.reply_to_id());
    case ReplyPreviewRole: return QString::fromStdString(message.reply_preview());
    case PinnedRole: return message.pinned();
    case DeletedRole: return message.deleted();
    case MessageIdRole:
        return qint64(message.message_id());
    case FromUserIdRole:
        return qint64(message.from_user_id());
    case FromMeRole:
        return message.from_user_id() == m_me;
    case TextRole:
        return QString::fromStdString(message.text());
    case TimestampRole:
        return qint64(message.timestamp_ms());
    case PendingRole:
        return item.pending;
    case MimeRole:
        return QString::fromStdString(message.attachment().mime());
    case FileIdRole:
        return message.has_attachment() ? QString::fromStdString(message.attachment().file_id())
                                        : QString();
    case FileNameRole:
        return message.has_attachment() ? QString::fromStdString(message.attachment().name())
                                        : QString();
    case FileSizeRole:
        return message.has_attachment() ? qint64(message.attachment().size()) : qint64(0);
    default:
        return {};
    }
}

QHash<int, QByteArray> ChatModel::roleNames() const
{
    return {
        {MessageIdRole, "messageId"},
        {ReactionsRole, "reactions"}, {MyReactionRole, "myReaction"},
        {SeenRole, "seen"}, {ReplyIdRole, "replyId"}, {ReplyPreviewRole, "replyPreview"},
        {PinnedRole, "pinned"}, {DeletedRole, "deleted"},
        {FromUserIdRole, "fromUserId"},
        {FromMeRole, "fromMe"},
        {TextRole, "text"},
        {TimestampRole, "timestamp"},
        {PendingRole, "pending"},
        {MimeRole, "mime"},
        {FileIdRole, "fileId"},
        {FileNameRole, "fileName"},
        {FileSizeRole, "fileSize"},
    };
}

void ChatModel::setContext(ConversationId conversation, UserId me)
{
    m_conversation = conversation;
    m_me = me;
}

void ChatModel::appendLocal(const QString &clientMsgId, const QString &text,
                            const proto::ChatAttachment &attachment)
{
    Item item;
    item.pending = true;
    item.message.set_client_msg_id(clientMsgId.toStdString());
    item.message.set_from_user_id(m_me);
    item.message.set_conversation_id(m_conversation);
    item.message.set_text(text.toStdString());
    item.message.set_timestamp_ms(QDateTime::currentMSecsSinceEpoch());
    if (!attachment.file_id().empty() || !attachment.name().empty())
        *item.message.mutable_attachment() = attachment;

    const int row = int(m_items.size());
    beginInsertRows({}, row, row);
    m_items.append(item);
    endInsertRows();
}

void ChatModel::reject(const QString &clientMsgId)
{
    for (int i=0;i<m_items.size();++i) {
        if (!m_items[i].pending || m_items[i].message.client_msg_id()!=clientMsgId.toStdString()) continue;
        beginRemoveRows({},i,i);
        m_items.removeAt(i);
        endRemoveRows();
        return;
    }
}

void ChatModel::appendOrConfirm(const proto::ChatEvt &message)
{
    if (m_conversation != 0 && message.conversation_id() != 0
        && message.conversation_id() != m_conversation) {
        return;
    }
    if (m_conversation == 0 && message.conversation_id() != 0)
        m_conversation = message.conversation_id();

    const QString clientId = QString::fromStdString(message.client_msg_id());
    if (!clientId.isEmpty()) {
        for (int row = 0; row < m_items.size(); ++row) {
            if (m_items[row].message.from_user_id() != message.from_user_id() || m_items[row].message.client_msg_id() != message.client_msg_id())
                continue;
            m_items[row].message = message;
            m_items[row].pending = false;
            const QModelIndex idx = index(row);
            Q_EMIT dataChanged(idx, idx);
            return;
        }
    }

    for (const Item &item : m_items) {
        if (message.message_id() != 0 && item.message.message_id() == message.message_id())
            return;
    }

    const int row = int(m_items.size());
    beginInsertRows({}, row, row);
    m_items.append({message, false});
    endInsertRows();
}

void ChatModel::prependHistory(const QList<proto::ChatEvt> &messages, bool hasMore)
{
    if (m_hasMore != hasMore) {
        m_hasMore = hasMore;
        Q_EMIT hasMoreChanged();
    }
    if (messages.isEmpty())
        return;

    QList<Item> fresh;
    fresh.reserve(messages.size());
    for (const proto::ChatEvt &message : messages) {
        bool known = false;
        for (const Item &item : m_items) {
            if ((message.message_id() != 0 && item.message.message_id() == message.message_id())
                || (!message.client_msg_id().empty()
                    && item.message.from_user_id() == message.from_user_id()
                    && item.message.client_msg_id() == message.client_msg_id())) {
                known = true;
                break;
            }
        }
        if (!known)
            fresh.append({message, false});
    }
    if (fresh.isEmpty())
        return;

    beginInsertRows({}, 0, int(fresh.size()) - 1);
    for (int i = fresh.size() - 1; i >= 0; --i)
        m_items.prepend(fresh.at(i));
    endInsertRows();
    Q_EMIT pinsChanged();
}

QVariantMap ChatModel::latestPin() const
{
    for (int row = int(m_items.size()) - 1; row >= 0; --row) {
        const auto &m = m_items.at(row).message;
        if (m.pinned() && !m.deleted()) {
            const auto &body = m.text().empty() ? m.attachment().name() : m.text();
            return {{"row",row},{"id",qint64(m.message_id())},{"preview",QString::fromStdString(body).simplified()}};
        }
    }
    return {};
}

MessageId ChatModel::newestIncoming() const
{
    for (auto i = m_items.crbegin(); i != m_items.crend(); ++i)
        if (i->message.from_user_id() != m_me) return i->message.message_id();
    return 0;
}

void ChatModel::apply(const proto::ChatAction &a)
{
    using A = proto::ChatAction;
    if (a.conversation_id() != m_conversation || !a.message_id()) return;
    for (int row = 0; row < m_items.size(); ++row) {
        auto &m = m_items[row].message;
        if (a.kind() == A::READ && a.actor_id() != m_me && m.from_user_id() == m_me
            && m.message_id() && m.message_id() <= a.message_id() && !m.seen()) {
            m.set_seen(true);
        } else if (a.kind() == A::DELETE_MESSAGE && m.reply_to_id() == a.message_id()) {
            m.clear_reply_preview();
        } else if (m.message_id() == a.message_id() && !m.deleted()) {
            if (a.kind() == A::DELETE_MESSAGE) {
                m.clear_attachment();
                m.clear_reactions();
                m.clear_text();
                m.clear_reply_preview();
                m.clear_reply_to_id();
                m.set_deleted(true);
                m.set_pinned(false);
            } else if (a.kind() == A::REACT) {
                if (a.reaction().empty()) m.mutable_reactions()->erase(a.actor_id());
                else (*m.mutable_reactions())[a.actor_id()] = a.reaction();
                if (a.reaction().empty()) m.mutable_reaction_names()->erase(a.actor_id());
                else (*m.mutable_reaction_names())[a.actor_id()]=a.actor_name();
            } else if (a.kind() == A::PIN || a.kind() == A::UNPIN) {
                m.set_pinned(a.kind() == A::PIN);
            } else continue;
        } else continue;
        Q_EMIT dataChanged(index(row), index(row));
    }
    if (a.kind() == A::PIN || a.kind() == A::UNPIN || a.kind() == A::DELETE_MESSAGE)
        Q_EMIT pinsChanged();
}

int ChatModel::rowForMessage(qint64 id) const
{
    for (int i=0; i<m_items.size(); ++i)
        if (qint64(m_items.at(i).message.message_id())==id) return i;
    return -1;
}

QVariantMap ChatModel::selection(int first, int last, QVariantMap base, bool select) const
{
    if (first > last) std::swap(first,last);
    for (int row = qMax(0,first); row <= last && row < rowCount(); ++row) {
        const auto &m = m_items.at(row).message;
        if (!m.message_id() || m.deleted()) continue;
        const auto key = QString::number(m.message_id());
        if (select) base.insert(key,m.from_user_id() == m_me);
        else base.remove(key);
    }
    return base;
}

QString ChatModel::selectedText(const QVariantMap &selection) const
{
    QStringList lines;
    for (const auto &item : m_items) {
        const auto &m = item.message;
        if (!m.deleted() && selection.contains(QString::number(m.message_id())))
            lines.append(QString::fromStdString(m.text().empty() ? m.attachment().name() : m.text()));
    }
    return lines.join('\n');
}

void ChatModel::clear()
{
    if (m_items.isEmpty() && !m_hasMore) {
        m_conversation = 0;
        return;
    }
    beginResetModel();
    m_items.clear();
    m_conversation = 0;
    endResetModel();
    Q_EMIT pinsChanged();
    if (m_hasMore) {
        m_hasMore = false;
        Q_EMIT hasMoreChanged();
    }
}

ConversationId ChatModel::conversation() const
{
    return m_conversation;
}

MessageId ChatModel::oldestMessageId() const
{
    for (const Item &item : m_items) {
        if (item.message.message_id() != 0)
            return item.message.message_id();
    }
    return 0;
}

bool ChatModel::hasMore() const
{
    return m_hasMore;
}

} // namespace qm
