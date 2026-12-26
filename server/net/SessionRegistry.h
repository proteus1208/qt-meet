#pragma once

#include <QHash>
#include <QList>
#include <QMultiHash>
#include <QObject>
#include <QReadWriteLock>

#include "common/Ids.h"
#include "messages.pb.h"

namespace qm {

class NetWorker;

/// Aim: thread-safe directory of who is online: ConnId -> owning NetWorker, ConnId <-> UserId.
/// The only way services send to clients (sendTo / sendToConn queue into the owning thread).
class SessionRegistry : public QObject
{
    Q_OBJECT

public:
    explicit SessionRegistry(QObject *parent = nullptr);
    ~SessionRegistry() override;

    int activity(UserId user, bool record = false);
    void registerConnection(ConnId conn, NetWorker *worker);
    void unregisterConnection(ConnId conn);

    bool bind(ConnId conn, UserId user, const QString &displayName,
              const QString &username = {});   // after successful login
    void unbind(ConnId conn);

    UserId        userOf(ConnId conn) const;
    QString       displayName(UserId user) const;
    QString       username(UserId user) const;
    QList<ConnId> connectionsOf(UserId user) const;
    // Transport connectivity is independent of a foreground chat.
    bool chatActive(UserId user) const;
    void setChatActive(ConnId conn, UserId user, bool active);
    void expireChatActivity();
    bool          isOnline(UserId user) const;
    QList<UserId> onlineUsers() const;

    void disconnectUser(UserId user);
    void sendToConn(ConnId conn, const proto::Envelope &envelope);
    void sendTo(UserId user, const proto::Envelope &envelope);
    void broadcast(const QList<UserId> &users, const proto::Envelope &envelope);
    void broadcastAll(const proto::Envelope &envelope);

Q_SIGNALS:
    void responseBytes(qint64 bytes,bool failed,const QString &category);
    void chatActivityChanged(qm::UserId user);
    void userOnline(qm::UserId user);
    void userOffline(qm::UserId user);

private:
    bool chatActiveLocked(UserId user) const;
    void dropActivityLocked(ConnId conn,UserId user);
    QHash<ConnId,qint64> m_foreground;
    QHash<UserId,QList<QPair<qint64,int>>> m_requests;
    mutable QReadWriteLock      m_lock;
    QHash<ConnId, NetWorker *>  m_workers;
    QHash<ConnId, UserId>       m_connUser;
    QMultiHash<UserId, ConnId>  m_userConns;
    QHash<UserId, QString>      m_names;
    QHash<UserId, QString>      m_usernames;
};

} // namespace qm
