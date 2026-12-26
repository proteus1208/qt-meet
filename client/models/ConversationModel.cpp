#include "ConversationModel.h"
#include <algorithm>
#include <QSet>

namespace qm {

ConversationModel::ConversationModel(QObject *parent)
    : QAbstractListModel(parent)
{
    connect(this,&QAbstractItemModel::dataChanged,this,&ConversationModel::totalUnreadChanged);
    connect(this,&QAbstractItemModel::rowsInserted,this,&ConversationModel::totalUnreadChanged);
    connect(this,&QAbstractItemModel::rowsRemoved,this,&ConversationModel::totalUnreadChanged);
    connect(this,&QAbstractItemModel::modelReset,this,&ConversationModel::totalUnreadChanged);
}

int ConversationModel::totalUnread() const
{
    int total=0;
    for (const auto &item:m_items) total+=item.unread;
    return total;
}

int ConversationModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_items.size());
}

QVariant ConversationModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};

    const Item &item = m_items.at(index.row());
    switch (role) {
    case ConversationIdRole:
        return qint64(item.id);
    case PeerUserIdRole:
        return qint64(item.peer);
    case Qt::DisplayRole:
    case TitleRole:
        return item.title;
    case LastTextRole:
        return item.lastText;
    case LastTimestampRole:
        return item.lastTimestamp;
    case SpaceKindRole: return item.spaceKind;
    case PictureRole: return item.picture;
    case UnreadRole:
        return item.unread;
    default:
        return {};
    }
}

QHash<int, QByteArray> ConversationModel::roleNames() const
{
    return {
        {ConversationIdRole, "conversationId"},
        {PeerUserIdRole, "peerUserId"},
        {TitleRole, "title"},
        {LastTextRole, "lastText"},
        {LastTimestampRole, "lastTimestamp"},
        {UnreadRole, "unread"},
        {SpaceKindRole,"spaceKind"},
        {PictureRole,"picture"},
    };
}

int ConversationModel::insertion(const Item &item) const
{
    const auto rank=m_pins.indexOf(QString::number(item.id));
    int pos=0;
    for (const auto &other : m_items) {
        const auto otherRank=m_pins.indexOf(QString::number(other.id));
        if (rank>=0 ? (otherRank<0 || rank<otherRank)
                    : (otherRank<0 && item.lastTimestamp>=other.lastTimestamp)) break;
        ++pos;
    }
    return pos;
}

void ConversationModel::order(const QStringList &pins)
{
    if (m_pins==pins) return;
    beginResetModel();
    m_pins=pins;
    std::stable_sort(m_items.begin(),m_items.end(),[this](const Item &a,const Item &b) {
        const auto x=m_pins.indexOf(QString::number(a.id)), y=m_pins.indexOf(QString::number(b.id));
        if (x==y) return a.lastTimestamp>b.lastTimestamp;
        return x>=0 && (y<0 || x<y);
    });
    endResetModel();
}

bool ConversationModel::clearThrough(ConversationId id, MessageId through, bool remove)
{
    for (int i=0; i<m_items.size(); ++i) {
        auto &item=m_items[i];
        if (item.id!=id || item.lastId>through) continue;
        if (remove) {
            beginRemoveRows({},i,i);
            m_items.removeAt(i);
            endRemoveRows();
        } else {
            item.lastText.clear();
            item.unread=0;
            Q_EMIT dataChanged(index(i),index(i));
        }
        return true;
    }
    return false;
}

void ConversationModel::upsertFromMessage(const proto::ChatEvt &message, const QString &title,
                                          UserId peer, bool unread, int initialUnread)
{
    const ConversationId id = message.conversation_id();
    if (id == 0)
        return;

    QString preview = QString::fromStdString(message.text()).trimmed();
    if (message.has_attachment()) {
        const auto mime=QString::fromStdString(message.attachment().mime());
        if (mime.startsWith("image/",Qt::CaseInsensitive)) preview=tr("🖼️ Image");
        else if (mime.startsWith("video/",Qt::CaseInsensitive)) preview=tr("🎬 Video");
        else if (preview.isEmpty()) preview=QStringLiteral("📎 %1").arg(QString::fromStdString(message.attachment().name()));
    }

    for (int row = 0; row < m_items.size(); ++row) {
        if (m_items[row].id != id)
            continue;
        // An acknowledgement can be replayed after newer messages arrived.
        if (message.message_id() && m_items[row].lastId > message.message_id())
            return;

        beginRemoveRows({}, row, row);
        Item item = m_items.takeAt(row);
        endRemoveRows();

        item.title = title.isEmpty() ? item.title : title;
        if (peer != 0)
            item.peer = peer;
        item.lastText = preview;
        item.lastTimestamp = message.timestamp_ms();
        item.lastId = message.message_id();
        if (unread)
            item.unread += 1;

        const auto pos=insertion(item);
        beginInsertRows({}, pos, pos);
        m_items.insert(pos,item);
        endInsertRows();
        return;
    }

    Item item;
    item.id = id;
    item.space = !message.space_title().empty();
    item.peer = peer;
    item.title = title;
    item.lastText = preview;
    item.lastTimestamp = message.timestamp_ms();
    item.lastId = message.message_id();
    item.unread = unread ? 1 : initialUnread;
    const auto pos=insertion(item);
    beginInsertRows({}, pos, pos);
    m_items.insert(pos,item);
    endInsertRows();
}

int ConversationModel::unread(ConversationId conversation) const
{
    for (const auto &item : m_items)
        if (item.id == conversation) return item.unread;
    return 0;
}

void ConversationModel::markRead(ConversationId conversation)
{
    for (int row = 0; row < m_items.size(); ++row) {
        if (m_items[row].id != conversation || m_items[row].unread == 0)
            continue;
        m_items[row].unread = 0;
        const QModelIndex idx = index(row);
        Q_EMIT dataChanged(idx, idx, {UnreadRole});
        return;
    }
}

void ConversationModel::deleted(ConversationId conversation, MessageId id, const QString &replacement)
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items[i].id == conversation && m_items[i].lastId == id) {
            m_items[i].lastText = replacement.isEmpty() ? tr("Message deleted") : replacement;
            Q_EMIT dataChanged(index(i), index(i), {LastTextRole});
        }
    }
}

void ConversationModel::syncSpaces(const QVariantList &spaces)
{
    QSet<ConversationId> joined;
    for (const auto &entry : spaces) {
        const auto row = entry.toMap();
        if (!row.value("member").toBool()) continue;
        const auto id = row.value("id").toULongLong();
        joined.insert(id);
        const auto title = row.value("title").toString();
        const auto kind = row.value("channel").toBool() ? QStringLiteral("channel") : QStringLiteral("group");
        const auto picture = row.value("picture").toString();
        auto it = std::find_if(m_items.begin(), m_items.end(), [id](const Item &i){ return i.id == id; });
        if (it != m_items.end()) {
            it->space = true;
            if (it->title != title || it->spaceKind!=kind || it->picture!=picture) {
                it->spaceKind=kind;
                it->picture=picture;
                it->title = title;
                const auto idx = index(int(it - m_items.begin()));
                Q_EMIT dataChanged(idx,idx,{TitleRole,SpaceKindRole,PictureRole});
            }
            continue;
        }
        Item item;
        item.space = true;
        item.spaceKind = kind;
        item.picture = picture;
        item.unread = row.value("unread").toInt();
        item.id = id;
        item.title = title;
        item.lastTimestamp = row.value("lastMs").toLongLong();
        item.lastText = row.value("preview").toString();
        if (item.lastText.isEmpty()) item.lastText = row.value("channel").toBool() ? tr("Channel") : tr("Group");
        const auto pos=insertion(item);
        beginInsertRows({},pos,pos);
        m_items.insert(pos,item);
        endInsertRows();
    }
    for (int i = int(m_items.size())-1; i >= 0; --i) {
        if (!m_items[i].space || joined.contains(m_items[i].id)) continue;
        beginRemoveRows({},i,i);
        m_items.removeAt(i);
        endRemoveRows();
    }
}

void ConversationModel::clear()
{
    m_pins.clear();
    if (m_items.isEmpty())
        return;
    beginResetModel();
    m_items.clear();
    endResetModel();
}

} // namespace qm
