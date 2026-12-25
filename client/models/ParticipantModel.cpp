#include "ParticipantModel.h"

namespace qm {

ParticipantModel::ParticipantModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int ParticipantModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_items.size());
}

QVariant ParticipantModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size())
        return {};
    const Item &item = m_items.at(index.row());
    const auto &user = item.participant.user();
    switch (role) {
    case UserIdRole:
        return qint64(user.id());
    case Qt::DisplayRole:
    case DisplayNameRole:
        return QString::fromStdString(user.display_name());
    case AudioOnRole:
        return item.participant.audio_on();
    case VideoOnRole:
        return item.participant.video_on();
    case SpeakingRole:
        return item.level > 0;
    case VoiceLevelRole:
        return item.level;
    case IsLocalRole:
        return item.local;
    default:
        return {};
    }
}

QHash<int, QByteArray> ParticipantModel::roleNames() const
{
    return {
        {UserIdRole, "userId"},
        {DisplayNameRole, "displayName"},
        {AudioOnRole, "audioOn"},
        {VideoOnRole, "videoOn"},
        {SpeakingRole, "speaking"},
        {VoiceLevelRole, "voiceLevel"},
        {IsLocalRole, "isLocal"},
    };
}

QVariantList ParticipantModel::presenters() const
{
    QVariantList ids;
    for (const auto &item:m_items)
        if (item.participant.screen_on()) ids.append(qint64(item.participant.user().id()));
    return ids;
}

void ParticipantModel::setLocalPresentation(bool active)
{
    for (auto &item:m_items) {
        if (!item.local || item.participant.screen_on()==active) continue;
        item.participant.set_screen_on(active);
        Q_EMIT presentersChanged();
        break;
    }
}

void ParticipantModel::setParticipants(const QList<proto::Participant> &participants, UserId localUser)
{
    beginResetModel();
    m_localUser = localUser;
    m_items.clear();
    for (const proto::Participant &p : participants) {
        Item item;
        item.participant = p;
        item.local = (p.user().id() == localUser);
        if (item.local)
            m_items.prepend(item);
        else
            m_items.append(item);
    }
    endResetModel();
    Q_EMIT presentersChanged();
}

void ParticipantModel::upsert(const proto::Participant &participant)
{
    const UserId id = participant.user().id();
    for (int row = 0; row < m_items.size(); ++row) {
        if (m_items[row].participant.user().id() != id)
            continue;
        const bool changed=m_items[row].participant.screen_on()!=participant.screen_on();
        m_items[row].participant = participant;
        if (changed) Q_EMIT presentersChanged();
        const QModelIndex idx = index(row);
        Q_EMIT dataChanged(idx, idx);
        return;
    }
    Item item;
    item.participant = participant;
    item.local = (id == m_localUser);
    const int row = item.local ? 0 : int(m_items.size());
    beginInsertRows({}, row, row);
    m_items.insert(row, item);
    endInsertRows();
    if (participant.screen_on()) Q_EMIT presentersChanged();
}

void ParticipantModel::remove(UserId user)
{
    for (int row = 0; row < m_items.size(); ++row) {
        if (m_items[row].participant.user().id() != user)
            continue;
        beginRemoveRows({}, row, row);
        m_items.removeAt(row);
        endRemoveRows();
        Q_EMIT presentersChanged();
        return;
    }
}

void ParticipantModel::setLevel(UserId user, int level)
{
    for (int row = 0; row < m_items.size(); ++row) {
        if (m_items[row].participant.user().id() != user)
            continue;
        if (m_items[row].level == level)
            return;
        m_items[row].level = level;
        const QModelIndex idx = index(row);
        Q_EMIT dataChanged(idx, idx, {SpeakingRole,VoiceLevelRole});
        return;
    }
}

void ParticipantModel::clear()
{
    if (m_items.isEmpty())
        return;
    beginResetModel();
    m_items.clear();
    endResetModel();
    Q_EMIT presentersChanged();
}

} // namespace qm
