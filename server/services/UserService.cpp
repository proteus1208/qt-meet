#include "UserService.h"
#include <QTimer>
#include <QDateTime>
#include <QFutureWatcher>

#include "common/EnvelopeFactory.h"
#include "net/SessionRegistry.h"
#include "storage/StorageManager.h"

namespace qm {

UserService::UserService(StorageManager *storage, SessionRegistry *sessions, QObject *parent)
    : QObject(parent)
    , m_storage(storage)
    , m_sessions(sessions)
{
    auto *sweep=new QTimer(this);
    connect(sweep,&QTimer::timeout,m_sessions,&SessionRegistry::expireChatActivity);
    sweep->start(10000);
}

void UserService::handle(const RequestContext &context, const proto::Envelope &envelope)
{
    if (!context.user) return;
    if (envelope.has_presence_evt()) {
        // Never trust client-supplied user IDs or timestamps.
        m_sessions->setChatActive(context.conn,context.user,envelope.presence_evt().presence()==proto::PRESENCE_ONLINE);
        return;
    }
    if (envelope.body_case() == proto::Envelope::kUserSearchReq)
        onSearch(context, envelope);
}

void UserService::publishPresence(UserId user)
{
    const auto stamp=QDateTime::currentMSecsSinceEpoch();
    const bool active=m_sessions->chatActive(user);
    auto *check=new QFutureWatcher<QSet<UserId>>(this);
    connect(check,&QFutureWatcherBase::finished,this,[this,user,stamp,active,check] {
        check->deleteLater();
        const auto hidden=check->result();
        if (hidden.contains(0) || active!=m_sessions->chatActive(user)) return;
        auto evt=EnvelopeFactory::event();
        auto *p=evt.mutable_presence_evt();
        p->set_user_id(user);
        p->set_last_active_ms(stamp);
        p->set_presence(active ? proto::PRESENCE_ONLINE : proto::PRESENCE_OFFLINE);
        auto recipients=m_sessions->onlineUsers();
        recipients.removeIf([&](UserId id) { return hidden.contains(id); });
        m_sessions->broadcast(recipients,evt);
    });
    check->setFuture(m_storage->presenceExclusions(user,stamp));
}

void UserService::onSearch(const RequestContext &context, const proto::Envelope &envelope)
{
    const auto &req = envelope.user_search_req();
    const QString query = QString::fromStdString(req.query());
    const int limit = req.limit() == 0 ? 50 : int(qBound(1u, req.limit(), 100u));

    proto::Envelope reply = EnvelopeFactory::reply(envelope);
    auto *res = reply.mutable_user_search_res();

    const QList<UserRecord> found = m_storage->searchUsers(query, limit, context.user).result();

    QList<UserId> ids;
    for (const auto &user:found) ids.append(user.id);
    const auto times=m_storage->lastActive(context.user,ids).result();
    for (const UserRecord &user : found) {
        auto *info = res->add_users();
        info->set_id(user.id);
        info->set_username(user.username.toStdString());
        info->set_display_name(user.displayName.toStdString());
        const auto last=times.value(user.id,-1);
        info->set_last_active_ms(last);
        info->set_presence(last>=0 && m_sessions->chatActive(user.id) ? proto::PRESENCE_ONLINE
                                                         : proto::PRESENCE_OFFLINE);
    }

    m_sessions->sendToConn(context.conn, reply);
}

} // namespace qm
