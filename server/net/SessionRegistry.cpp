#include "SessionRegistry.h"
#include <QDateTime>

#include "NetWorker.h"
#include "common/Logger.h"

namespace qm {

SessionRegistry::SessionRegistry(QObject *parent)
    : QObject(parent)
{
}

SessionRegistry::~SessionRegistry() = default;

void SessionRegistry::registerConnection(ConnId conn, NetWorker *worker)
{
    QWriteLocker locker(&m_lock);
    m_workers.insert(conn, worker);
}

void SessionRegistry::unregisterConnection(ConnId conn)
{
    UserId user = 0;
    {
        QWriteLocker locker(&m_lock);
        m_workers.remove(conn);
        user = m_connUser.take(conn);
        if (user != 0) {
            dropActivityLocked(conn,user);
            m_userConns.remove(user, conn);
            if (!m_userConns.contains(user)) {
                locker.unlock();
                Q_EMIT userOffline(user);
                return;
            }
        }
    }
}

bool SessionRegistry::bind(ConnId conn, UserId user, const QString &displayName,
                           const QString &username)
{
    if (conn == 0 || user == 0)
        return false;

    bool becameOnline = false;
    {
        QWriteLocker locker(&m_lock);
        if (!m_workers.contains(conn))
            return false;

        if (m_connUser.value(conn)==user) return true;
        if (const UserId old = m_connUser.value(conn, 0); old != 0 && old != user) {
            dropActivityLocked(conn,old);
            m_userConns.remove(old, conn);
            if (!m_userConns.contains(old))
                QMetaObject::invokeMethod(this, [this, old] { Q_EMIT userOffline(old); },
                                          Qt::QueuedConnection);
        }

        becameOnline = !m_userConns.contains(user);
        m_connUser.insert(conn, user);
        m_userConns.insert(user, conn);
        m_names.insert(user, displayName);
        if (!username.isEmpty())
            m_usernames.insert(user, username);
    }

    if (becameOnline)
        Q_EMIT userOnline(user);
    return true;
}

void SessionRegistry::unbind(ConnId conn)
{
    UserId user = 0;
    bool wentOffline = false;
    {
        QWriteLocker locker(&m_lock);
        user = m_connUser.take(conn);
        if (user == 0)
            return;
        dropActivityLocked(conn,user);
        m_userConns.remove(user, conn);
        wentOffline = !m_userConns.contains(user);
    }
    if (wentOffline)
        Q_EMIT userOffline(user);
}

UserId SessionRegistry::userOf(ConnId conn) const
{
    QReadLocker locker(&m_lock);
    return m_connUser.value(conn, 0);
}

QString SessionRegistry::displayName(UserId user) const
{
    QReadLocker locker(&m_lock);
    const QString name = m_names.value(user);
    return name.isEmpty() ? QStringLiteral("user-%1").arg(user) : name;
}

QString SessionRegistry::username(UserId user) const
{
    QReadLocker locker(&m_lock);
    return m_usernames.value(user);
}

QList<ConnId> SessionRegistry::connectionsOf(UserId user) const
{
    QReadLocker locker(&m_lock);
    return m_userConns.values(user);
}

bool SessionRegistry::chatActiveLocked(UserId user) const
{
    auto it=m_userConns.constFind(user);
    while (it!=m_userConns.cend() && it.key()==user) {
        if (m_foreground.contains(it.value())) return true;
        ++it;
    }
    return false;
}

bool SessionRegistry::chatActive(UserId user) const
{
    QReadLocker lock(&m_lock);
    return chatActiveLocked(user);
}

void SessionRegistry::dropActivityLocked(ConnId conn,UserId user)
{
    if (m_foreground.remove(conn) && !chatActiveLocked(user))
        QMetaObject::invokeMethod(this,[this,user]{ Q_EMIT chatActivityChanged(user); },Qt::QueuedConnection);
}

void SessionRegistry::setChatActive(ConnId conn,UserId user,bool active)
{
    QWriteLocker lock(&m_lock);
    if (!user || m_connUser.value(conn)!=user) return;
    if (!active) { dropActivityLocked(conn,user); return; }
    const bool wasActive=chatActiveLocked(user);
    m_foreground[conn]=QDateTime::currentMSecsSinceEpoch();
    lock.unlock();
    if (!wasActive) Q_EMIT chatActivityChanged(user);
}

void SessionRegistry::expireChatActivity()
{
    QWriteLocker lock(&m_lock);
    const auto oldest=QDateTime::currentMSecsSinceEpoch()-75000;
    for (const auto conn:m_foreground.keys())
        if (m_foreground.value(conn)<oldest) dropActivityLocked(conn,m_connUser.value(conn));
}

bool SessionRegistry::isOnline(UserId user) const
{
    QReadLocker locker(&m_lock);
    return m_userConns.contains(user);
}

QList<UserId> SessionRegistry::onlineUsers() const
{
    QReadLocker locker(&m_lock);
    return m_userConns.uniqueKeys();
}

// Aggregate per second so memory stays bounded even during large transfers.
int SessionRegistry::activity(UserId user, bool record)
{
    QWriteLocker lock(&m_lock);
    if (!record && !m_requests.contains(user)) return 0;
    auto &buckets = m_requests[user];
    const auto now = QDateTime::currentSecsSinceEpoch();
    while (!buckets.isEmpty() && buckets.first().first <= now-60) buckets.removeFirst();
    if (record) {
        if (buckets.isEmpty() || buckets.last().first!=now) buckets.append({now,0});
        ++buckets.last().second;
    }
    int total = 0;
    for (const auto &b : buckets) total += b.second;
    if (!total) m_requests.remove(user);
    return total;
}

void SessionRegistry::disconnectUser(UserId user)
{
    QReadLocker lock(&m_lock);
    for (auto id : m_userConns.values(user)) {
        if (auto *worker = m_workers.value(id))
            QMetaObject::invokeMethod(worker, [worker, id] { worker->closeConnection(id); },
                                      Qt::QueuedConnection);
    }
}

void SessionRegistry::sendToConn(ConnId conn, const proto::Envelope &envelope)
{
    NetWorker *worker = nullptr;
    {
        QReadLocker locker(&m_lock);
        worker = m_workers.value(conn, nullptr);
    }
    if (!worker)
        return;

    QString category;
    if (envelope.has_error()) category="Protocol "+QString::fromStdString(proto::ErrorCode_Name(envelope.error().code()));
    else if (envelope.has_login_res() && !envelope.login_res().ok()) category="Sign-in rejected";
    else if (envelope.has_account_result() && !envelope.account_result().error().empty()) category="Account action rejected";
    Q_EMIT responseBytes(envelope.ByteSizeLong(),!category.isEmpty(),category);
    QMetaObject::invokeMethod(worker, "send", Qt::QueuedConnection,
                              Q_ARG(qm::ConnId, conn),
                              Q_ARG(qm::proto::Envelope, envelope));
}

void SessionRegistry::sendTo(UserId user, const proto::Envelope &envelope)
{
    const QList<ConnId> conns = connectionsOf(user);
    for (ConnId conn : conns)
        sendToConn(conn, envelope);
}

void SessionRegistry::broadcast(const QList<UserId> &users, const proto::Envelope &envelope)
{
    for (UserId user : users)
        sendTo(user, envelope);
}

void SessionRegistry::broadcastAll(const proto::Envelope &envelope)
{
    const QList<UserId> users = onlineUsers();
    broadcast(users, envelope);
}

} // namespace qm
