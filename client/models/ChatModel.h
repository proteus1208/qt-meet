#pragma once

#include <QAbstractListModel>
#include <QSet>
#include <QList>

#include "common/Ids.h"
#include "messages.pb.h"

namespace qm {

/// Aim: messages of the open conversation, oldest first; supports optimistic local echo
/// (pending until the server's ChatEvt with the same client_msg_id arrives).
class ChatModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap latestPin READ latestPin NOTIFY pinsChanged)
    Q_PROPERTY(bool hasMore READ hasMore NOTIFY hasMoreChanged)

public:
    enum Role {
        MessageIdRole = Qt::UserRole + 1,
        FromUserIdRole,
        FromMeRole,
        TextRole,
        TimestampRole,
        PendingRole, ClientIdRole, FailureRole, DayRole, StartsGroupRole, EndsGroupRole,
        MimeRole,
        FileIdRole,
        FileNameRole,
        FileSizeRole,
        EditedRole, TransferRole, SeenRole, ReplyIdRole, ReplyPreviewRole, PinnedRole, DeletedRole, ReactionsRole, MyReactionRole,
    };

    explicit ChatModel(QObject *parent = nullptr);

    int                    rowCount(const QModelIndex &parent = {}) const override;
    QVariant               data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setContext(ConversationId conversation, UserId me);
    void appendLocal(const proto::ChatSend &send, qint64 created, const QString &failure);
    void appendOrConfirm(const proto::ChatEvt &message);
    void prependHistory(const QList<proto::ChatEvt> &messages, bool hasMore);
    void clear();
    void apply(const proto::ChatAction &action);
    void reject(const QString &clientMsgId);
    MessageId newestIncoming() const;
    QVariantMap latestPin() const;
    Q_INVOKABLE QVariantMap latestEditable() const;
    Q_INVOKABLE int rowForMessage(qint64 id) const;
    Q_INVOKABLE QVariantMap selection(int first, int last, QVariantMap base, bool select) const;
    Q_INVOKABLE QString selectedText(const QVariantMap &selection) const;

    ConversationId conversation() const;
    MessageId      oldestMessageId() const;
    bool           hasMore() const;

Q_SIGNALS:
    void hasMoreChanged();
    void pinsChanged();

private:
    struct Item
    {
        proto::ChatEvt message;
        bool           pending = false;
        QString        failure;
    };

    bool grouped(int previous) const;
    void regroup(int row);
    int insertionRow(MessageId id) const;
    // Confirmed messages are sorted by server id. Pending sends form a short suffix.
    QSet<QPair<UserId,QByteArray>> m_delivered;
    QList<Item>    m_items;
    ConversationId m_conversation = 0;
    UserId         m_me = 0;
    bool           m_hasMore = false;
};

} // namespace qm
