#pragma once

#include <QAbstractListModel>
#include <QList>

#include "common/Ids.h"
#include "messages.pb.h"

namespace qm {

/// Aim: recent conversations list (direct chats and meeting chats), newest activity first,
/// with unread counters.
class ConversationModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int totalUnread READ totalUnread NOTIFY totalUnreadChanged)

public:
    enum Role {
        ConversationIdRole = Qt::UserRole + 1,
        PeerUserIdRole,
        TitleRole,
        LastTextRole,
        LastTimestampRole,
        UnreadRole,
        SpaceKindRole,
        PictureRole,
    };

    explicit ConversationModel(QObject *parent = nullptr);

    int                    rowCount(const QModelIndex &parent = {}) const override;
    QVariant               data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void upsertFromMessage(const proto::ChatEvt &message, const QString &title, UserId peer, bool unread, int initialUnread = 0);
    int unread(ConversationId conversation) const;
    void order(const QStringList &pins);
    bool clearThrough(ConversationId id, MessageId through, bool remove);
    void markRead(ConversationId conversation);
    void deleted(ConversationId conversation, MessageId id, const QString &replacement = {});
    void syncSpaces(const QVariantList &spaces);
    void clear();
    int totalUnread() const;

Q_SIGNALS:
    void totalUnreadChanged();

private:
    struct Item
    {
        ConversationId id = 0;
        UserId         peer = 0;
        QString        title;
        MessageId lastId = 0;
        QString        lastText;
        qint64         lastTimestamp = 0;
        bool           space = false;
        QString        spaceKind;
        QString        picture;
        int            unread = 0;
    };

    int insertion(const Item &item) const;
    QStringList m_pins;
    QList<Item> m_items;
};

} // namespace qm
