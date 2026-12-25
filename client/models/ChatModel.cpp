#include "ChatModel.h"

#include <QDateTime>
#include <algorithm>

namespace qm {

ChatModel::ChatModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int ChatModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_items.size());
}

bool ChatModel::grouped(int previous) const
{
    if (previous<0 || previous+1>=m_items.size()) return false;
    const auto &a=m_items.at(previous).message;
    const auto &b=m_items.at(previous+1).message;
    return a.from_user_id()==b.from_user_id() && !a.deleted() && !b.deleted()
        && qAbs(a.timestamp_ms()-b.timestamp_ms())<=10*60*1000
        && QDateTime::fromMSecsSinceEpoch(a.timestamp_ms()).date()==QDateTime::fromMSecsSinceEpoch(b.timestamp_ms()).date();
}

void ChatModel::regroup(int row)
{
    if (row>=0 && row<m_items.size())
        Q_EMIT dataChanged(index(row),index(row),{StartsGroupRole,EndsGroupRole});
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
    case EditedRole: return message.edited();
    case TransferRole: return QString::fromStdString(message.transfer_kind());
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
    case PendingRole: return item.pending && item.failure.isEmpty();
    case FailureRole: return item.failure;
    case ClientIdRole: return QString::fromStdString(message.client_msg_id());
    case DayRole: return QDateTime::fromMSecsSinceEpoch(message.timestamp_ms()).date().toString(Qt::ISODate);
    case StartsGroupRole: return !grouped(index.row()-1);
    case EndsGroupRole: return !grouped(index.row());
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
        {EditedRole, "edited"}, {TransferRole,"transferKind"}, {PinnedRole, "pinned"}, {DeletedRole, "deleted"},
        {FromUserIdRole, "fromUserId"},
        {FromMeRole, "fromMe"},
        {TextRole, "text"},
        {TimestampRole, "timestamp"},
        {PendingRole, "pending"}, {ClientIdRole,"clientId"}, {FailureRole,"failure"},
        {DayRole,"dayKey"}, {StartsGroupRole,"startsGroup"}, {EndsGroupRole,"endsGroup"},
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

void ChatModel::appendLocal(const proto::ChatSend &send, qint64 created, const QString &failure)
{
    if (m_delivered.contains({m_me,QByteArray::fromStdString(send.client_msg_id())})) return;
    for (int i=rowCount()-1;i>=0 && m_items.at(i).pending;--i) {
        auto &current=m_items[i];
        if (current.message.from_user_id()!=m_me || current.message.client_msg_id()!=send.client_msg_id()) continue;
        if (current.pending && current.failure!=failure) {
            current.failure=failure;
            Q_EMIT dataChanged(index(i),index(i),{PendingRole,FailureRole});
        }
        return;
    }
    Item item;
    item.pending=true;
    item.failure=failure;
    item.message.set_client_msg_id(send.client_msg_id());
    item.message.set_from_user_id(m_me);
    item.message.set_conversation_id(m_conversation);
    item.message.set_text(send.text());
    item.message.set_timestamp_ms(created);
    if (send.has_attachment()) *item.message.mutable_attachment()=send.attachment();
    if (send.reply_to_id()) {
        item.message.set_reply_to_id(send.reply_to_id());
        const int parent=rowForMessage(send.reply_to_id());
        if (parent>=0) {
            const auto &m=m_items.at(parent).message;
            item.message.set_reply_preview(m.text().empty()?m.attachment().name():m.text());
        }
    }
    const int row=rowCount();
    beginInsertRows({},row,row);
    m_items.append(item);
    endInsertRows();
    regroup(row-1);
}

void ChatModel::reject(const QString &clientMsgId)
{
    const auto key=clientMsgId.toStdString();
    for (int i=rowCount()-1;i>=0 && m_items.at(i).pending;--i) {
        if (m_items[i].message.client_msg_id()!=key) continue;
        beginRemoveRows({},i,i);
        m_items.removeAt(i);
        endRemoveRows();
        regroup(i-1);
        regroup(i);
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

    // Keep confirmed rows in server order, even if a retry was acknowledged
    // after newer events. Local drafts stay together at the bottom.
    const int insertion = insertionRow(message.message_id());
    if (message.message_id() && insertion < rowCount() &&
        m_items.at(insertion).message.message_id() == message.message_id()) return;
    if (!message.client_msg_id().empty()) {
        const QPair<UserId,QByteArray> key{message.from_user_id(),QByteArray::fromStdString(message.client_msg_id())};
        if (m_delivered.contains(key)) return;
        m_delivered.insert(key);
        for (int row = rowCount()-1; row >= 0 && m_items.at(row).pending; --row) {
            if (m_items.at(row).message.from_user_id() != message.from_user_id() ||
                m_items.at(row).message.client_msg_id() != message.client_msg_id()) continue;
            if (insertion < row) {
                beginMoveRows({}, row, row, {}, insertion);
                m_items.move(row, insertion);
                endMoveRows();
                regroup(row);
                regroup(row+1);
                row = insertion;
            }
            m_items[row].message = message;
            m_items[row].pending = false;
            m_items[row].failure.clear();
            regroup(row-1);
            regroup(row+1);
            const QModelIndex idx = index(row);
            Q_EMIT dataChanged(idx, idx);
            return;
        }
    }

    beginInsertRows({}, insertion, insertion);
    m_items.insert(insertion, Item{message, false, {}});
    endInsertRows();
    regroup(insertion-1);
    regroup(insertion+1);
    if (message.pinned()) Q_EMIT pinsChanged();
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
        if (rowForMessage(message.message_id()) >= 0) continue;
        if (!message.client_msg_id().empty()) {
            if (m_delivered.contains({message.from_user_id(),QByteArray::fromStdString(message.client_msg_id())})) continue;
            if (message.from_user_id()==m_me && !m_items.isEmpty() && m_items.constLast().pending) {
                bool pending=false;
                for (auto it=m_items.crbegin();it!=m_items.crend() && it->pending;++it) {
                    if (it->message.client_msg_id()==message.client_msg_id()) { pending=true; break; }
                }
                if (pending) { appendOrConfirm(message); continue; }
            }
        }
        fresh.append({message, false, {}});
    }
    // A replay may already have confirmed a row inside this history page.
    // Only the prefix preceding all loaded messages can be prepended in bulk.
    while (!fresh.isEmpty() && !m_items.isEmpty() && !m_items.first().pending
           && fresh.last().message.message_id() >= m_items.first().message.message_id())
        appendOrConfirm(fresh.takeLast().message);
    if (fresh.isEmpty())
        return;

    beginInsertRows({}, 0, int(fresh.size()) - 1);
    for (int i = fresh.size() - 1; i >= 0; --i) {
        const auto &message=fresh.at(i).message;
        if (!message.client_msg_id().empty())
            m_delivered.insert({message.from_user_id(),QByteArray::fromStdString(message.client_msg_id())});
        m_items.prepend(std::move(fresh[i]));
    }
    endInsertRows();
    regroup(fresh.size());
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
        } else if (a.kind()==A::EDIT && m.reply_to_id()==a.message_id()) {
            m.set_reply_preview(QString::fromStdString(a.replacement_text()).left(120).toStdString());
        } else if (a.kind() == A::DELETE_MESSAGE && m.reply_to_id() == a.message_id()) {
            m.clear_reply_preview();
        } else if (m.message_id() == a.message_id() && !m.deleted()) {
            if (a.kind()==A::EDIT) {
                m.set_text(a.replacement_text());
                m.set_edited(true);
            } else if (a.kind() == A::ATTACHMENT_EXPIRED) {
                m.clear_attachment();
                m.set_text(a.replacement_text());
            } else if (a.kind() == A::DELETE_MESSAGE) {
                m.clear_attachment();
                m.clear_reactions();
                m.clear_text();
                m.clear_reply_preview();
                m.clear_reply_to_id();
                m.set_deleted(true);
                regroup(row-1);
                regroup(row+1);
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
    if (a.kind()==A::EDIT || a.kind() == A::PIN || a.kind() == A::UNPIN || a.kind() == A::DELETE_MESSAGE || a.kind() == A::ATTACHMENT_EXPIRED)
        Q_EMIT pinsChanged();
}

QVariantMap ChatModel::latestEditable() const
{
    for (auto it=m_items.crbegin();it!=m_items.crend();++it) {
        const auto &m=it->message;
        if (m.from_user_id()==m_me && m.message_id() && !m.deleted() && !m.has_attachment()
            && !m.text().empty() && m.transfer_kind().empty())
            return {{"id",qint64(m.message_id())},{"body",QString::fromStdString(m.text())}};
    }
    return {};
}

int ChatModel::insertionRow(MessageId id) const
{
    const auto it = std::lower_bound(m_items.cbegin(),m_items.cend(),id,
        [](const Item &item, MessageId target) {
            return !item.pending && item.message.message_id()<target;
        });
    return int(it - m_items.cbegin());
}

int ChatModel::rowForMessage(qint64 id) const
{
    if (id<=0) return -1;
    const int row=insertionRow(MessageId(id));
    return row<rowCount() && m_items.at(row).message.message_id()==MessageId(id) ? row : -1;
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
    m_delivered.clear();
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
