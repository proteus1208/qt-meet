#include <QTimeZone>
#include "StorageManager.h"
#include "ChatSpaces.h"
#include "ChatSearch.h"
#include "Accounts.h"
#include "AttachmentStore.h"
#include <limits>

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QPromise>
#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QUuid>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>
#include <QUrl>

#include <atomic>
#include <memory>

#include "common/Logger.h"

namespace qm {

namespace {


// SQLite extended result code SQLITE_CONSTRAINT_UNIQUE.
const QString kUniqueViolation = QStringLiteral("2067");

QString nextConnectionName()
{
    static std::atomic<int> counter{0};
    return QStringLiteral("qm-storage-%1").arg(++counter);
}

QString likePattern(const QString &query)
{
    QString escaped = query.trimmed();
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('%'), QStringLiteral("\\%"));
    escaped.replace(QLatin1Char('_'), QStringLiteral("\\_"));
    return QLatin1Char('%') + escaped + QLatin1Char('%');
}

UserRecord readUser(const QSqlQuery &q)
{
    UserRecord user;
    user.id = q.value(0).toULongLong();
    user.username = q.value(1).toString();
    user.displayName = q.value(2).toString();
    user.passwordHash = q.value(3).toByteArray();
    user.salt = q.value(4).toByteArray();
    user.createdMs = q.value(5).toLongLong();
    user.approved = q.value(6).toBool();
    user.service = q.value(7).toString();
    user.restrictedUntil = q.value(8).toLongLong();
    user.roleName = q.value(9).toString();
    user.canCreateGroup = q.value(10).toBool();
    user.canCreateChannel = q.value(11).toBool();
    user.organization=q.value(12).toString();
    user.admin=q.value(13).toBool();
    return user;
}

constexpr auto kUserColumns = "id, username, display_name, password_hash, salt, created_ms, approved, service, restricted_until, role_name, can_group, can_channel, organization, is_admin";

} // namespace

StorageManager::StorageManager(const QString &databasePath, QObject *parent)
    : QObject(parent)
    , m_databasePath(databasePath)
    , m_connectionName(nextConnectionName())
{
}

StorageManager::~StorageManager()
{
    stop();
}

template <typename T>
QFuture<T> StorageManager::post(std::function<T()> job)
{
    auto promise = std::make_shared<QPromise<T>>();
    QFuture<T> future = promise->future();
    promise->start();

    if (!m_worker || !m_thread.isRunning()) {
        qCWarning(lcStorage) << "Storage job submitted while storage is stopped";
        promise->addResult(T{});
        promise->finish();
        return future;
    }

    QMetaObject::invokeMethod(m_worker, [promise, job = std::move(job)] {
        promise->addResult(job());
        promise->finish();
    }, Qt::QueuedConnection);
    return future;
}

QFuture<bool> StorageManager::start(bool initialize)
{
    if (m_thread.isRunning())
        return post<bool>([this,initialize] {
            if (!QSqlDatabase::database(m_connectionName,false).isOpen()) return false;
            if (!initialize || m_initialized) return true;
            if (!m_schemaStatus.isEmpty()) return false; // Retry only after a clean close.
            return m_initialized=migrate();
        });

    m_worker = new QObject;
    m_worker->moveToThread(&m_thread);
    m_thread.setObjectName(QStringLiteral("StorageThread"));
    m_thread.start();

    m_initialized=false;
    m_schemaStatus.clear();
    return post<bool>([this, initialize] {
        if (!openDatabase()) {
            // Only an unconfigured installation may fall back, and only when
            // no connection was established. Never hide a migration failure.
            if (!m_tryPostgres || !m_database.postgres || QFileInfo::exists(m_databasePath)
                || QSqlDatabase::database(m_connectionName,false).isOpen()) return false;
            closeDatabase();
            qWarning("First start: PostgreSQL unavailable. Selecting SQLite.");
            m_database.postgres=false;
            m_schemaStatus.clear();
            if (!openDatabase()) return false;
        }
        return !initialize || (m_initialized=migrate());
    });
}

void StorageManager::stop()
{
    if (!m_worker)
        return;

    if (m_thread.isRunning()) {
        QMetaObject::invokeMethod(m_worker, [this] { closeDatabase(); },
                                  Qt::BlockingQueuedConnection);
        m_thread.quit();
        m_thread.wait();
    }
    delete m_worker;
    m_worker = nullptr;
}

QFuture<std::optional<UserRecord>> StorageManager::userByName(const QString &username)
{
    return post<std::optional<UserRecord>>([this, username]() -> std::optional<UserRecord> {
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        q.prepare(QStringLiteral("SELECT %1 FROM users WHERE lower(username) = lower(?)").arg(kUserColumns));
        q.addBindValue(username);
        if (!q.exec()) {
            qCWarning(lcStorage) << "userByName failed:" << q.lastError().text();
            return std::nullopt;
        }
        if (!q.next())
            return std::nullopt;
        return readUser(q);
    });
}

QFuture<std::optional<UserRecord>> StorageManager::userById(UserId id)
{
    return post<std::optional<UserRecord>>([this, id]() -> std::optional<UserRecord> {
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        q.prepare(QStringLiteral("SELECT %1 FROM users WHERE id = ?").arg(kUserColumns));
        q.addBindValue(qint64(id));
        if (!q.exec()) {
            qCWarning(lcStorage) << "userById failed:" << q.lastError().text();
            return std::nullopt;
        }
        if (!q.next())
            return std::nullopt;
        return readUser(q);
    });
}

QFuture<std::optional<UserRecord>> StorageManager::createUser(const UserRecord &user)
{
    return post<std::optional<UserRecord>>([this, user]() -> std::optional<UserRecord> {
        UserRecord created = user;
        created.username=created.username.trimmed();
        if (created.username.isEmpty() || !identityError(QSqlDatabase::database(m_connectionName,false),created.username,{}).isEmpty())
            return std::nullopt;
        if (created.createdMs == 0)
            created.createdMs = QDateTime::currentMSecsSinceEpoch();

        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        q.prepare(QStringLiteral(
            "INSERT INTO users (username, display_name, password_hash, salt, created_ms, approved, role_name,birthday,organization) "
            "VALUES (?, ?, ?, ?, ?, ?, '',?,?) RETURNING id"));
        q.addBindValue(created.username);
        q.addBindValue(created.displayName);
        q.addBindValue(created.passwordHash);
        q.addBindValue(created.salt);
        q.addBindValue(created.createdMs);
        q.addBindValue(int(created.approved));
        q.addBindValue(created.birthday.isEmpty()?QStringLiteral(""):created.birthday);
        q.addBindValue(created.organization.isEmpty()?QStringLiteral(""):created.organization);
        if (!q.exec()) {
            if (q.lastError().nativeErrorCode() != kUniqueViolation)
                qCWarning(lcStorage) << "createUser failed:" << q.lastError().text();
            return std::nullopt;
        }
        if (!q.next()) return std::nullopt;
        created.id = q.value(0).toULongLong();
        return created;
    });
}

QFuture<bool> StorageManager::approveUser(UserId id)
{
    return post<bool>([this, id] {
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        q.prepare("UPDATE users SET approved=1 WHERE id=? AND approved=0 AND service=''");
        q.addBindValue(qint64(id));
        return q.exec() && q.numRowsAffected() == 1;
    });
}

QFuture<bool> StorageManager::updatePassword(UserId id, const QByteArray &salt, const QByteArray &hash)
{
    return post<bool>([this, id, salt, hash] {
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        q.prepare("UPDATE users SET password_hash=?, salt=? WHERE id=? AND service='' ");
        q.addBindValue(hash);
        q.addBindValue(salt);
        q.addBindValue(qint64(id));
        return q.exec() && q.numRowsAffected() == 1;
    });
}

QFuture<QList<UserRecord>> StorageManager::searchUsers(const QString &query, int limit, UserId excludeId, bool includePending)
{
    return post<QList<UserRecord>>([this, query, limit, excludeId, includePending] {
        QList<UserRecord> out;
        const QString pattern = likePattern(query);

        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        q.prepare(QStringLiteral(
            R"(SELECT %1 FROM users
               WHERE (lower(username) LIKE lower(?) ESCAPE '\' OR lower(display_name) LIKE lower(?) ESCAPE '\')
                 AND id <> ? AND service NOT IN ('news','removed') AND ((approved = 1 AND service='') OR ? = 1)
               ORDER BY coalesce((SELECT (
                       SELECT m.timestamp_ms FROM messages m
                       WHERE m.conversation_id=c.id AND m.id>coalesce(h.through_id,0) AND m.deleted=0
                       ORDER BY m.id DESC LIMIT 1)
                   FROM conversation_members peer
                   JOIN conversations c ON c.id=peer.conversation_id AND c.direct_key IS NOT NULL
                   JOIN conversation_members me ON me.conversation_id=c.id AND me.user_id=?
                   LEFT JOIN cleared_chats h ON h.conversation_id=c.id AND h.user_id=me.user_id
                   WHERE peer.user_id=users.id LIMIT 1),0) DESC,created_ms DESC,id DESC
               LIMIT ?)").arg(QString::fromLatin1(kUserColumns)+(includePending ?
                    ",avatar_rev,(SELECT until_ms FROM wallets WHERE uid=users.id),(SELECT frame_premium FROM plan_price WHERE id=1)" : "")));
        q.addBindValue(pattern);
        q.addBindValue(pattern);
        q.addBindValue(qint64(excludeId));
        q.addBindValue(int(includePending));
        q.addBindValue(qint64(excludeId));
        q.addBindValue(limit < 0 ? std::numeric_limits<int>::max() : limit);
        if (!q.exec()) {
            qCWarning(lcStorage) << "searchUsers failed:" << q.lastError().text();
            return out;
        }
        const auto now=QDateTime::currentMSecsSinceEpoch();
        while (q.next()) {
            auto user=readUser(q);
            if (includePending) {
                user.avatarRevision=q.value(14).toLongLong();
                user.premium=q.value(15).toLongLong()>now;
                user.premiumFrame=user.premium && q.value(16).toBool();
            }
            out.append(user);
        }
        return out;
    });
}

namespace {
bool adminChat(QSqlDatabase db,UserId user,ConversationId room)
{
    QSqlQuery q(db);
    q.prepare("SELECT 1 FROM conversations c JOIN conversation_members a ON a.conversation_id=c.id "
              "JOIN users u ON u.id=a.user_id AND u.service='news' JOIN conversation_members b ON b.conversation_id=c.id "
              "WHERE c.id=? AND c.kind=? AND b.user_id=?");
    q.addBindValue(qint64(room));
    q.addBindValue(int(ConversationRecord::Kind::Direct));
    q.addBindValue(qint64(user));
    return q.exec() && q.next();
}
}

QFuture<ConversationId> StorageManager::adminDirect(UserId user,ConversationId room,UserId peer)
{
    return post<ConversationId>([this,user,room,peer] {
        auto db=QSqlDatabase::database(m_connectionName,false);
        auto id=room;
        if (!id && peer) {
            QSqlQuery q(db);
            q.prepare("SELECT id FROM conversations WHERE direct_key=?");
            q.addBindValue(QString("%1:%2").arg(qMin(user,peer)).arg(qMax(user,peer)));
            if (q.exec() && q.next()) id=q.value(0).toULongLong();
        }
        return id && adminChat(db,user,id) ? id : ConversationId(0);
    });
}

QFuture<bool> StorageManager::adminAttachment(const QString &id)
{
    return post<bool>([this,id] {
        QSqlQuery q(QSqlDatabase::database(m_connectionName,false));
        q.prepare("SELECT 1 FROM admin_uploads WHERE file_id=?");
        q.addBindValue(id);
        return q.exec() && q.next();
    });
}

QFuture<QHash<UserId,qint64>> StorageManager::lastActive(UserId viewer,QList<UserId> users)
{
    return post<QHash<UserId,qint64>>([this,viewer,users] {
        QHash<UserId,qint64> times;
        if (users.isEmpty()) return times;
        QSqlQuery q(QSqlDatabase::database(m_connectionName,false));
        QStringList placeholders;
        for (qsizetype i=0;i<users.size();++i) placeholders.append("?");
        q.prepare("SELECT id,CASE WHEN EXISTS (SELECT 1 FROM blocked_peers b WHERE "
                  "(b.user_id=? AND b.peer=u.id) OR (b.user_id=u.id AND b.peer=?)) THEN -1 ELSE last_active_ms END "
                  "FROM users u WHERE id IN ("+placeholders.join(',')+")");
        q.addBindValue(qint64(viewer)); q.addBindValue(qint64(viewer));
        for (auto id:users) q.addBindValue(qint64(id));
        if (q.exec()) while(q.next()) times[q.value(0).toULongLong()]=q.value(1).toLongLong();
        return times;
    });
}

QFuture<QSet<UserId>> StorageManager::presenceExclusions(UserId user,qint64 stamp)
{
    return post<QSet<UserId>>([this,user,stamp] {
        QSqlQuery q(QSqlDatabase::database(m_connectionName,false));
        if (stamp) {
            q.prepare("UPDATE users SET last_active_ms=? WHERE id=? AND last_active_ms<?");
            q.addBindValue(stamp); q.addBindValue(qint64(user)); q.addBindValue(stamp);
            q.exec();
        }
        QSet<UserId> hidden;
        q.prepare("SELECT peer FROM blocked_peers WHERE user_id=? UNION SELECT user_id FROM blocked_peers WHERE peer=?");
        q.addBindValue(qint64(user)); q.addBindValue(qint64(user));
        if (!q.exec()) return QSet<UserId>{0}; // fail closed
        while (q.next()) hidden.insert(q.value(0).toULongLong());
        return hidden;
    });
}

QFuture<bool> StorageManager::blocked(UserId first, UserId second)
{
    return post<bool>([this,first,second] {
        QSqlQuery q(QSqlDatabase::database(m_connectionName,false));
        q.prepare("SELECT 1 FROM blocked_peers WHERE (user_id=? AND peer=?) OR (peer=? AND user_id=?)");
        for (auto id : {first,second,first,second}) q.addBindValue(qint64(id));
        return !q.exec() || q.next();
    });
}

QFuture<QVariantList> StorageManager::usageRows()
{
    return post<QVariantList>([this] {
        const auto now=QDateTime::currentMSecsSinceEpoch();
        QSqlQuery q(QSqlDatabase::database(m_connectionName,false));
        q.prepare(R"(SELECT u.id,u.display_name,u.username,
            CASE WHEN w.until_ms>? THEN p.net_premium ELSE p.monthly_bytes END,coalesce(sum(m.volume),0) AS used
            FROM users u CROSS JOIN plan_price p LEFT JOIN wallets w ON w.uid=u.id
            LEFT JOIN monthly_usage m ON m.uid=u.id AND m.period=CAST(w.cycle_start AS TEXT)
                AND w.cycle_start>? AND m.kind NOT IN ('images','videos')
            WHERE u.service='' AND u.approved=1 AND p.id=1
            GROUP BY u.id,u.display_name,u.username,w.until_ms,p.net_premium,p.monthly_bytes ORDER BY used DESC,u.id)");
        q.addBindValue(now); q.addBindValue(now-30LL*86400000);
        QVariantList result;
        if (q.exec()) while(q.next()) result.append(QVariantMap{{"id",q.value(0)},{"name",q.value(1)},
            {"username",q.value(2)},{"cap",q.value(3)},{"used",q.value(4)}});
        return result;
    });
}

QFuture<qint64> StorageManager::databaseSize()
{
    return post<qint64>([this] {
        QSqlQuery q(QSqlDatabase::database(m_connectionName,false));
        return q.exec(m_database.postgres ? "SELECT pg_database_size(current_database())" :
            "SELECT page_count*page_size FROM pragma_page_count(),pragma_page_size()") && q.next()
            ? q.value(0).toLongLong() : -1LL;
    });
}

QFuture<bool> StorageManager::recordActivity(QList<UserId> online,QSet<UserId> active,int seconds)
{
    return post<bool>([this,online,active,seconds] {
        auto db=QSqlDatabase::database(m_connectionName,false);
        if (!db.transaction()) return false;
        QSqlQuery q(db);
        const auto now=QDateTime::currentMSecsSinceEpoch();
        if (!q.prepare("UPDATE users SET last_use=?,focus_seconds=focus_seconds+? WHERE id=? AND service=''")) {
            db.rollback(); return false;
        }
        for (auto id:online) {
            q.bindValue(0,now);
            q.bindValue(1,active.contains(id) ? qBound(0,seconds,30) : 0);
            q.bindValue(2,qint64(id));
            if (!q.exec()) { db.rollback(); return false; }
        }
        if (db.commit()) return true;
        db.rollback();
        return false;
    });
}

QFuture<QVariantMap> StorageManager::account(UserId user,const QVariantMap &request,bool localAdmin)
{
    return post<QVariantMap>([this,user,request,localAdmin] {
        auto result=accounts::execute(QSqlDatabase::database(m_connectionName,false),user,request,localAdmin);
        if (!result.error.isEmpty()) return QVariantMap{{"error",result.error}};
        if (localAdmin && request.value("op")=="EXPIRE_INACTIVE") {
            const auto root=defaultAttachmentRoot();
            attachments::reclaim(QSqlDatabase::database(m_connectionName,false),root,result.state.take("hashes").toStringList());
            static const QRegularExpression valid("^[a-f0-9-]{36}[.](png|bin)$");
            for (const auto &asset:result.state.take("removedAssets").toStringList())
                if (!root.isEmpty() && valid.match(asset).hasMatch()) QFile::remove(root+"/notices/"+asset);
        }
        for (const auto &pin:result.removedPins) Q_EMIT pinRemoved(pin.first,pin.second);
        for (const auto &notice : result.notices) {
            Q_EMIT messageChanged(notice.second.conversation_id());
            Q_EMIT privateNews(notice.first,notice.second);
            if (!result.broadcast) Q_EMIT accountChanged(notice.first);
        }
        if (result.broadcast) Q_EMIT accountChanged(0);
        return result.state;
    });
}

QFuture<bool> StorageManager::admitCall(UserId caller,UserId other)
{
    return post<bool>([this,caller,other] {
        auto db=QSqlDatabase::database(m_connectionName,false);
        if (!db.transaction()) return false;
        if (accounts::meter(db,caller,"calls",1,0) && accounts::meter(db,other,"calls",1,0) && db.commit()) return true;
        db.rollback();
        return false;
    });
}

QFuture<bool> StorageManager::meter(UserId user,const QString &kind,qint64 count,qint64 bytes,bool checkOnly)
{
    return post<bool>([this,user,kind,count,bytes,checkOnly] {
        return accounts::meter(QSqlDatabase::database(m_connectionName,false),user,kind,count,bytes,checkOnly);
    });
}

QFuture<std::optional<proto::PersonalState>> StorageManager::personal(UserId user, proto::PersonalRequest request)
{
    using R = proto::PersonalRequest;
    using Result = std::optional<proto::PersonalState>;
    return post<Result>([this,user,request]() -> Result {
        auto db=QSqlDatabase::database(m_connectionName,false);
        QSqlQuery q(db);
        const qint64 me=user, peer=request.peer();
        const auto run=[&](const QString &sql,const QVariantList &args) {
            q.finish();
            if (!q.prepare(sql)) return false;
            for (const auto &arg : args) q.addBindValue(arg);
            if (q.exec()) return true;
            qCWarning(lcStorage) << "Personal chat query failed" << q.lastError().text();
            return false;
        };
        if (me<=0) return {};
        if (request.action()!=R::LIST && request.action()!=R::BIRTHDAY &&
            (peer<=0 || peer==me || !run("SELECT 1 FROM users WHERE id=? AND service=''",{peer}) || !q.next())) return {};
        switch (request.action()) {
        case R::LIST: break;
        case R::BIRTHDAY: {
            const QString date=QString::fromStdString(request.birthday());
            if (!date.isEmpty() && (date.size()!=5 || !QDate::fromString("2000-"+date,"yyyy-MM-dd").isValid())) return {};
            if (!run("UPDATE users SET birthday=? WHERE id=?",{date.isEmpty()?QStringLiteral(""):date,me})) return {};
            break;
        }
        case R::BLOCK:
            if (!run("INSERT INTO blocked_peers(user_id,peer) VALUES(?,?) ON CONFLICT DO NOTHING",{me,peer})) return {};
            break;
        case R::UNBLOCK:
            if (!run("DELETE FROM blocked_peers WHERE user_id=? AND peer=?",{me,peer})) return {};
            break;
        case R::CLEAR: case R::DELETE_CHAT: {
            // Resolve both parties from authenticated membership. A group ID can never be targeted.
            if (!run("SELECT c.id,coalesce(max(m.id),0) FROM conversations c "
                     "JOIN conversation_members a ON a.conversation_id=c.id AND a.user_id=? "
                     "JOIN conversation_members b ON b.conversation_id=c.id AND b.user_id=? "
                     "LEFT JOIN messages m ON m.conversation_id=c.id WHERE c.kind=? GROUP BY c.id",
                     {me,peer,int(ConversationRecord::Kind::Direct)}) || !q.next()) return {};
            const auto id=q.value(0), through=q.value(1);
            q.finish();
            if (!db.transaction()) return {};
            QList<qint64> targets{me};
            if (request.both()) targets.append(peer);
            for (auto target : targets) {
                if (!run("INSERT INTO cleared_chats(user_id,conversation_id,through_id,removed) VALUES(?,?,?,?) "
                         "ON CONFLICT(user_id,conversation_id) DO UPDATE SET through_id=excluded.through_id,removed=excluded.removed",
                         {target,id,through,int(request.action()==R::DELETE_CHAT)})) {
                    db.rollback();
                    return {};
                }
            }
            // Keep a file available while either party can see it. When both
            // have cleared a message, retain its caption and filename for audit.
            if (!run("SELECT min(coalesce(h.through_id,0)) FROM conversation_members c "
                     "LEFT JOIN cleared_chats h ON h.user_id=c.user_id AND h.conversation_id=c.conversation_id "
                     "WHERE c.conversation_id=?",{id}) || !q.next()) { db.rollback(); return {}; }
            const auto hidden=q.value(0).toLongLong();
            q.finish();
            if (hidden>0 &&
                (!run("UPDATE files SET orphan_ms=? WHERE file_id IN "
                      "(SELECT file_id FROM messages WHERE conversation_id=? AND id<=? AND file_id IS NOT NULL) "
                      "AND NOT EXISTS (SELECT 1 FROM messages m WHERE m.file_id=files.file_id AND (m.conversation_id<>? OR m.id>?))",
                      {QDateTime::currentMSecsSinceEpoch(),id,hidden,id,hidden})
                 || !run("UPDATE messages SET text=coalesce(nullif(text,'') || ' ','') || '[' || "
                         "coalesce((SELECT name FROM files WHERE file_id=messages.file_id),'Attachment') || ']',file_id=NULL "
                         "WHERE conversation_id=? AND id<=? AND file_id IS NOT NULL",{id,hidden}))) {
                db.rollback();
                return {};
            }
            if (!db.commit()) { db.rollback(); return {}; }
            break;
        }
        default: return {};
        }
        proto::PersonalState result;
        if (!run("SELECT birthday FROM users WHERE id=?",{me}) || !q.next()) return {};
        result.set_birthday(q.value(0).toString().toStdString());
        if (!run("SELECT peer FROM blocked_peers WHERE user_id=?",{me})) return {};
        while (q.next()) result.add_blocked(q.value(0).toULongLong());
        if (!run("SELECT conversation_id,through_id,removed FROM cleared_chats WHERE user_id=?",{me})) return {};
        while (q.next()) {
            auto *cut=result.add_cleared();
            cut->set_conversation(q.value(0).toULongLong());
            cut->set_through(q.value(1).toULongLong());
            cut->set_removed(q.value(2).toBool());
        }
        // Only indicate who has a birthday today. Do not publish stored dates.
        if (!run(R"(SELECT u.id,u.display_name FROM users u WHERE u.id<>? AND u.approved=1
                     AND u.service='' AND u.birthday=? AND u.restricted_until>=0
                     AND NOT EXISTS (SELECT 1 FROM blocked_peers b WHERE (b.user_id=? AND b.peer=u.id)
                             OR (b.peer=? AND b.user_id=u.id)))",
                 {me,QDate::currentDate().toString("MM-dd"),me,me})) return {};
        while (q.next()) {
            auto id=q.value(0).toULongLong();
            result.add_birthdays_today(id);
            (*result.mutable_birthday_names())[id]=q.value(1).toString().toStdString();
        }
        return result;
    });
}

QFuture<ConversationId> StorageManager::directConversation(UserId a, UserId b)
{
    return post<ConversationId>([this, a, b]() -> ConversationId {
        if (a == 0 || b == 0 || a == b)
            return 0;

        const UserId lo = qMin(a, b);
        const UserId hi = qMax(a, b);
        const QString key = QStringLiteral("%1:%2").arg(lo).arg(hi);
        QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);

        {
            QSqlQuery q(db);
            q.prepare(QStringLiteral("SELECT id FROM conversations WHERE direct_key = ?"));
            q.addBindValue(key);
            if (!q.exec()) {
                qCWarning(lcStorage) << "directConversation lookup failed:" << q.lastError().text();
                return 0;
            }
            if (q.next())
                return q.value(0).toULongLong();
        }

        if (!db.transaction()) {
            qCWarning(lcStorage) << "directConversation begin failed:" << db.lastError().text();
            return 0;
        }

        ConversationId id = 0;
        {
            QSqlQuery q(db);
            q.prepare(QStringLiteral(
                "INSERT INTO conversations (kind, direct_key, created_ms) VALUES (?, ?, ?) RETURNING id"));
            q.addBindValue(int(ConversationRecord::Kind::Direct));
            q.addBindValue(key);
            q.addBindValue(QDateTime::currentMSecsSinceEpoch());
            if (!q.exec()) {
                // Concurrent create: look up again.
                db.rollback();
                QSqlQuery again(db);
                again.prepare(QStringLiteral("SELECT id FROM conversations WHERE direct_key = ?"));
                again.addBindValue(key);
                if (again.exec() && again.next())
                    return again.value(0).toULongLong();
                qCWarning(lcStorage) << "directConversation insert failed:" << q.lastError().text();
                return 0;
            }
            if (!q.next()) { db.rollback(); return 0; }
            id = q.value(0).toULongLong();
        }

        for (UserId member : {lo, hi}) {
            QSqlQuery q(db);
            q.prepare(QStringLiteral(
                "INSERT INTO conversation_members (conversation_id, user_id) VALUES (?, ?)"));
            q.addBindValue(qint64(id));
            q.addBindValue(qint64(member));
            if (!q.exec()) {
                qCWarning(lcStorage) << "directConversation member failed:" << q.lastError().text();
                db.rollback();
                return 0;
            }
        }

        if (!db.commit()) {
            qCWarning(lcStorage) << "directConversation commit failed:" << db.lastError().text();
            return 0;
        }
        return id;
    });
}

QFuture<ConversationId> StorageManager::createMeetingConversation(const QList<UserId> &members)
{
    return post<ConversationId>([this, members]() -> ConversationId {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
        if (!db.transaction())
            return 0;

        ConversationId id = 0;
        {
            QSqlQuery q(db);
            q.prepare(QStringLiteral(
                "INSERT INTO conversations (kind, direct_key, created_ms) VALUES (?, NULL, ?) RETURNING id"));
            q.addBindValue(int(ConversationRecord::Kind::Meeting));
            q.addBindValue(QDateTime::currentMSecsSinceEpoch());
            if (!q.exec()) {
                db.rollback();
                qCWarning(lcStorage) << "createMeetingConversation failed:" << q.lastError().text();
                return 0;
            }
            if (!q.next()) { db.rollback(); return 0; }
            id = q.value(0).toULongLong();
        }

        for (UserId member : members) {
            if (member == 0)
                continue;
            QSqlQuery q(db);
            q.prepare(QStringLiteral(
                "INSERT INTO conversation_members (conversation_id, user_id) VALUES (?, ?) ON CONFLICT DO NOTHING"));
            q.addBindValue(qint64(id));
            q.addBindValue(qint64(member));
            if (!q.exec()) {
                db.rollback();
                return 0;
            }
        }

        if (!db.commit())
            return 0;
        return id;
    });
}

QFuture<bool> StorageManager::addMember(ConversationId conversation, UserId user)
{
    return post<bool>([this, conversation, user] {
        if (conversation == 0 || user == 0)
            return false;
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        q.prepare(QStringLiteral(
            "INSERT INTO conversation_members (conversation_id, user_id) VALUES (?, ?) ON CONFLICT DO NOTHING"));
        q.addBindValue(qint64(conversation));
        q.addBindValue(qint64(user));
        if (!q.exec()) {
            qCWarning(lcStorage) << "addMember failed:" << q.lastError().text();
            return false;
        }
        return true;
    });
}

QFuture<QPair<UserId,ConversationId>> StorageManager::ensureNews()
{
    return post<QPair<UserId,ConversationId>>([this]() -> QPair<UserId,ConversationId> {
        auto db = QSqlDatabase::database(m_connectionName,false);
        if (!db.transaction()) return {};
        QSqlQuery q(db);
        auto fail = [&] { q.finish(); db.rollback(); return QPair<UserId,ConversationId>{}; };
        if (!q.exec("SELECT u.id,s.conversation_id FROM users u JOIN chat_spaces s ON s.owner_id=u.id "
                    "WHERE u.service='news'")) return fail();
        qint64 owner = 0, id = 0;
        if (q.next()) {
            owner = q.value(0).toLongLong();
            id = q.value(1).toLongLong();
        } else {
            const auto now = QDateTime::currentMSecsSinceEpoch();
            q.prepare("INSERT INTO users(username,display_name,password_hash,salt,created_ms,approved,service) "
                      "VALUES(?,'Admin',?,?,?,0,'news') RETURNING id");
            q.addBindValue("admin_" + QUuid::createUuid().toString(QUuid::Id128));
            q.addBindValue(QByteArray("disabled"));
            q.addBindValue(QByteArray("disabled"));
            q.addBindValue(now);
            if (!q.exec() || !q.next()) return fail();
            owner = q.value(0).toLongLong();
            q.finish();
            q.prepare("INSERT INTO conversations(kind,created_ms) VALUES(?,?) RETURNING id");
            q.addBindValue(int(ConversationRecord::Kind::Channel));
            q.addBindValue(now);
            if (!q.exec() || !q.next()) return fail();
            id = q.value(0).toLongLong();
            q.finish();
            q.prepare("INSERT INTO chat_spaces(conversation_id,title,owner_id) VALUES(?,'Admin news',?)");
            q.addBindValue(id);
            q.addBindValue(owner);
            if (!q.exec()) return fail();
        }
        q.finish();
        q.prepare("INSERT INTO conversation_members(conversation_id,user_id) SELECT ?,id FROM users "
                  "WHERE (service='' AND approved=1) OR id=? ON CONFLICT DO NOTHING");
        q.addBindValue(id);
        q.addBindValue(owner);
        if (!q.exec() || !db.commit()) return fail();
        return {owner,id};
    });
}

QFuture<bool> StorageManager::setCreationRights(UserId id, const QString &role, bool groups, bool channels, bool admin)
{
    return post<bool>([this,id,name=role.simplified(),groups,channels,admin] {
        if (name.size()>40) return false;
        auto db=QSqlDatabase::database(m_connectionName,false);
        if (!db.transaction()) return false;
        QSqlQuery q(db);
        q.prepare("UPDATE users SET role_name=?,can_group=?,can_channel=?,is_admin=? WHERE id=? AND service=''");
        q.addBindValue(name.isEmpty() ? QStringLiteral("") : name);
        q.addBindValue(int(groups));
        q.addBindValue(int(channels));
        q.addBindValue(int(admin));
        q.addBindValue(qint64(id));
        if (!q.exec() || q.numRowsAffected()!=1) { db.rollback(); return false; }
        q.prepare(admin ?
            "INSERT INTO chat_writers(conversation_id,user_id) SELECT s.conversation_id,? FROM chat_spaces s JOIN users u ON u.id=s.owner_id WHERE u.service='news' ON CONFLICT DO NOTHING" :
            "DELETE FROM chat_writers WHERE user_id=? AND conversation_id IN (SELECT s.conversation_id FROM chat_spaces s JOIN users u ON u.id=s.owner_id WHERE u.service='news')");
        q.addBindValue(qint64(id));
        if (!q.exec() || !db.commit()) { db.rollback(); return false; }
        Q_EMIT accountChanged(0); // the role is displayed in everyone's contact list
        return true;
    });
}

QFuture<QVariantList> StorageManager::adminThread(UserId admin, UserId peer, MessageId before)
{
    // Derive the room from its members. Opening an empty thread must not
    // create a conversation or allow a caller to supply another room's ID.
    return post<QVariantList>([this,admin,peer,before] {
        QVariantList result;
        QSqlQuery q(QSqlDatabase::database(m_connectionName,false));
        q.prepare(R"(SELECT m.id,m.from_user,m.text,m.timestamp_ms,m.deleted,f.name,m.conversation_id,
                 m.pinned,m.reply_to,coalesce(nullif(p.text,''),pf.name),ra.emoji,rb.emoji,
                 coalesce(seen.last_seen,0)>=m.id,coalesce(opened.last_seen,0)>=m.id,m.file_id,f.mime,f.blob_path,m.edited,f.size
          FROM conversations c
          JOIN conversation_members a ON a.conversation_id=c.id AND a.user_id=?
          JOIN users sender ON sender.id=a.user_id AND sender.service='news'
          JOIN conversation_members b ON b.conversation_id=c.id AND b.user_id=?
          JOIN users u ON u.id=b.user_id AND ((u.service='' AND u.approved=1) OR (u.service='news' AND b.user_id=a.user_id))
          JOIN messages m ON m.conversation_id=c.id AND m.recipient=0
          LEFT JOIN files f ON f.file_id=m.file_id
          LEFT JOIN cleared_chats h ON h.conversation_id=c.id AND h.user_id=a.user_id
          LEFT JOIN messages p ON p.id=m.reply_to AND p.conversation_id=c.id AND p.deleted=0 AND p.id>coalesce(h.through_id,0)
          LEFT JOIN files pf ON pf.file_id=p.file_id
          LEFT JOIN reactions ra ON ra.message_id=m.id AND ra.user_id=a.user_id
          LEFT JOIN reactions rb ON rb.message_id=m.id AND rb.user_id=b.user_id
          LEFT JOIN chat_reads seen ON seen.conversation_id=c.id AND seen.user_id=b.user_id
          LEFT JOIN chat_reads opened ON opened.conversation_id=c.id AND opened.user_id=a.user_id
          WHERE c.kind=? AND m.id>coalesce(h.through_id,0) AND m.id<? ORDER BY m.id DESC LIMIT 60)");
        q.addBindValue(qint64(admin));
        q.addBindValue(qint64(peer));
        q.addBindValue(int(peer==admin ? ConversationRecord::Kind::Channel : ConversationRecord::Kind::Direct));
        q.addBindValue(before ? qint64(before) : std::numeric_limits<qint64>::max());
        if (!q.exec()) {
            qCWarning(lcStorage) << "Admin conversation:" << q.lastError().text();
            return result;
        }
        while (q.next()) {
            const bool deleted=q.value(4).toBool();
            const auto mime=q.value(15).toString();
            const bool photo=!deleted && (mime=="image/jpeg" || mime=="image/png" || mime=="image/webp" || mime=="image/gif");
            result.prepend(QVariantMap{{"fileId",deleted ? QString() : q.value(14).toString()},
                {"photo",photo ? QUrl::fromLocalFile(q.value(16).toString()) : QUrl()},
                {"mediaUrl",!deleted && !q.value(16).toString().isEmpty() && (photo || mime.startsWith("video/") || mime.startsWith("audio/"))
                     ? QUrl::fromLocalFile(q.value(16).toString()) : QUrl()},
                {"mime",!deleted && (!mime.startsWith("image/") || photo) ? mime : QString()},
                {"fileSize",deleted ? 0 : q.value(18).toLongLong()},
                {"id",q.value(0)},{"mine",q.value(1).toULongLong()==admin},
                {"text",deleted ? QString() : q.value(2).toString()},{"time",q.value(3)},{"deleted",deleted},
                {"file",deleted ? QString() : q.value(5).toString()},{"room",q.value(6)},
                {"edited",q.value(17).toBool()},{"pinned",q.value(7).toBool()},{"replyId",q.value(8)},{"reply",q.value(9).toString().left(120)},
                {"mineEmoji",deleted ? QString() : q.value(10).toString()},
                {"peerEmoji",deleted ? QString() : q.value(11).toString()},
                {"seen",q.value(12).toBool()},{"opened",q.value(13).toBool()}});
        }
        return result;
    });
}

QFuture<bool> StorageManager::subscribeNews(UserId user)
{
    return post<bool>([this,user] {
        QSqlQuery q(QSqlDatabase::database(m_connectionName,false));
        q.prepare("INSERT INTO conversation_members(conversation_id,user_id) "
                  "SELECT s.conversation_id,? FROM chat_spaces s JOIN users u ON u.id=s.owner_id "
                  "WHERE u.service='news' ON CONFLICT DO NOTHING");
        q.addBindValue(qint64(user));
        return q.exec();
    });
}

QFuture<bool> StorageManager::restrictAccount(UserId user, qint64 until)
{
    return post<bool>([this,user,until] {
        QSqlQuery q(QSqlDatabase::database(m_connectionName,false));
        q.prepare("UPDATE users SET restricted_until=? WHERE id=? AND service<>'news'");
        q.addBindValue(until);
        q.addBindValue(qint64(user));
        return q.exec() && q.numRowsAffected()==1;
    });
}

QFuture<QString> StorageManager::issueBotKey(const QString &name, UserId rotate)
{
    return post<QString>([this,name,rotate]() -> QString {
        auto label = name.simplified();
        if (!rotate && (label.isEmpty() || label.size()>64)) return {};
        QByteArray bytes(32,Qt::Uninitialized);
        for (auto &b : bytes) b = char(QRandomGenerator::system()->bounded(256));
        const auto key = "qm_" + bytes.toHex();
        const auto digest = QString::fromLatin1(QCryptographicHash::hash(key,QCryptographicHash::Sha256).toHex());
        QSqlQuery q(QSqlDatabase::database(m_connectionName,false));
        if (rotate) {
            q.prepare("UPDATE users SET bot_hash=? WHERE id=? AND service='bot'");
            q.addBindValue(digest);
            q.addBindValue(qint64(rotate));
        } else {
            q.prepare("INSERT INTO users(username,display_name,password_hash,salt,created_ms,approved,service,bot_hash) "
                      "VALUES(?,?,?,?,?,0,'bot',?)");
            q.addBindValue("bot_" + QUuid::createUuid().toString(QUuid::Id128).left(12));
            q.addBindValue(label + " [bot]");
            q.addBindValue(QByteArray("disabled"));
            q.addBindValue(QByteArray("disabled"));
            q.addBindValue(QDateTime::currentMSecsSinceEpoch());
            q.addBindValue(digest);
        }
        if (!q.exec() || q.numRowsAffected()!=1) return {};
        return QString::fromLatin1(key);
    });
}

QFuture<UserId> StorageManager::botByKey(const QByteArray &key)
{
    return post<UserId>([this,key]() -> UserId {
        QSqlQuery q(QSqlDatabase::database(m_connectionName,false));
        q.prepare("SELECT id FROM users WHERE service='bot' AND bot_hash=? "
                  "AND restricted_until>=0 AND restricted_until<=?");
        q.addBindValue(QString::fromLatin1(QCryptographicHash::hash(key,QCryptographicHash::Sha256).toHex()));
        q.addBindValue(QDateTime::currentMSecsSinceEpoch());
        return q.exec() && q.next() ? q.value(0).toULongLong() : 0;
    });
}

QFuture<bool> StorageManager::isMember(ConversationId conversation, UserId user, bool writing)
{
    return post<bool>([this,conversation,user,writing] {
        return chatAccess(QSqlDatabase::database(m_connectionName,false),conversation,user,writing);
    });
}

QFuture<proto::SpaceList> StorageManager::spaces(UserId user, const proto::SpaceRequest &request, bool admin)
{
    return post<proto::SpaceList>([this,user,request,admin] {
        auto db = QSqlDatabase::database(m_connectionName,false);
        if (!admin || request.action()!=proto::SpaceRequest::DELETE_SPACE || m_databasePath.isEmpty()) {
            auto result=manageChatSpaces(db,user,request,admin);
            if (request.parent_group() && result.created()) Q_EMIT accountChanged(0);
            return result;
        }

        // Collect content hashes, never deletion paths supplied by a client.
        QSqlQuery q(db);
        q.prepare("SELECT DISTINCT f.sha256 FROM files f JOIN messages m ON m.file_id=f.file_id "
                  "WHERE m.conversation_id=?");
        q.addBindValue(qint64(request.id()));
        QStringList candidates;
        if (!q.exec()) {
            proto::SpaceList error;
            error.set_error("Could not enumerate attachments.");
            return error;
        }
        while (q.next()) candidates.append(q.value(0).toString());
        q.finish();
        auto result=manageChatSpaces(db,user,request,admin);
        if (!result.error().empty()) return result;
        const auto root=defaultAttachmentRoot();
        attachments::reclaim(db,root,candidates);
        if (!candidates.isEmpty()) Q_EMIT accountChanged(0);
        return result;
    });
}

QFuture<QList<UserId>> StorageManager::members(ConversationId conversation)
{
    return post<QList<UserId>>([this, conversation] {
        QList<UserId> out;
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        q.prepare(QStringLiteral(
            "SELECT user_id FROM conversation_members WHERE conversation_id = ?"));
        q.addBindValue(qint64(conversation));
        if (!q.exec()) {
            qCWarning(lcStorage) << "members failed:" << q.lastError().text();
            return out;
        }
        while (q.next())
            out.append(q.value(0).toULongLong());
        return out;
    });
}

QFuture<std::optional<proto::ChatSearchRes>> StorageManager::searchMessages(UserId viewer,const proto::ChatSearchReq &req)
{
    return post<std::optional<proto::ChatSearchRes>>([this,viewer,req] {
        return searchVisible(QSqlDatabase::database(m_connectionName,false),viewer,req);
    });
}

QFuture<QVariantMap> StorageManager::audit(ConversationId room,const QString &query,bool removedOnly,MessageId after,int category,qint64 fromMs,qint64 untilMs,bool hideDeleted)
{
    return post<QVariantMap>([this,room,query,removedOnly,after,category,fromMs,untilMs,hideDeleted] {
        return auditMessages(QSqlDatabase::database(m_connectionName,false),room,query,removedOnly,after,category,fromMs,untilMs,hideDeleted);
    });
}

QFuture<QList<RecentChatRecord>> StorageManager::recentChats(UserId user)
{
    return post<QList<RecentChatRecord>>([this, user] {
        QList<RecentChatRecord> rows;
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        q.prepare(QStringLiteral(R"(
            SELECT u.id, u.display_name, c.id, case when m.id<=h.through_id then '' when m.deleted=1 then 'Message deleted' when lower(f.mime) like 'image/%' then '🖼️ Image' when lower(f.mime) like 'video/%' then '🎬 Video' else substr(coalesce(nullif(m.text, ''), f.name), 1, 160) end,
                   m.timestamp_ms,
                   (SELECT count(*) FROM messages x WHERE x.conversation_id=c.id AND x.deleted=0
                     AND x.id>coalesce(h.through_id,0) AND x.from_user<>me.user_id AND x.id>coalesce((SELECT last_seen FROM chat_reads
                       WHERE user_id=me.user_id AND conversation_id=c.id),0)),m.id
              FROM conversation_members me
              JOIN conversations c ON c.id = me.conversation_id AND c.kind = ?
              JOIN conversation_members peer ON peer.conversation_id = c.id AND peer.user_id != me.user_id
              JOIN users u ON u.id = peer.user_id
              JOIN messages m ON m.id = (SELECT max(id) FROM messages WHERE conversation_id = c.id)
              LEFT JOIN files f ON f.file_id = m.file_id
              LEFT JOIN cleared_chats h ON h.user_id=me.user_id AND h.conversation_id=c.id
             WHERE me.user_id = ? AND (coalesce(h.removed,0)=0 OR m.id>h.through_id)
             ORDER BY m.id DESC LIMIT 100)"));
        q.addBindValue(int(ConversationRecord::Kind::Direct));
        q.addBindValue(qint64(user));
        if (!q.exec())
            qCWarning(lcStorage) << "Recent chats failed:" << q.lastError().text();
        while (q.next())
            rows.append({q.value(0).toULongLong(), q.value(1).toString(), q.value(2).toULongLong(),
                         q.value(3).toString(), q.value(4).toLongLong(), q.value(5).toInt(), q.value(6).toULongLong()});
        return rows;
    });
}

QFuture<bool> StorageManager::savePinOrder(ConversationId room,UserId user,QList<MessageId> order)
{
    return post<bool>([this,room,user,order] {
        auto db=QSqlDatabase::database(m_connectionName,false);
        if (!db.transaction()) return false;
        QSqlQuery q(db);
        q.prepare("UPDATE messages SET pin_rank=? WHERE id=? AND conversation_id=? AND pinned_by=? AND pinned=1");
        int rank=0;
        for (auto id:order) {
            q.bindValue(0,rank++);
            q.bindValue(1,qint64(id));
            q.bindValue(2,qint64(room));
            q.bindValue(3,qint64(user));
            if (!q.exec()) { db.rollback(); return false; }
        }
        if (db.commit()) return true;
        db.rollback();
        return false;
    });
}

QFuture<bool> StorageManager::changeMessage(ConversationId conversation, MessageId id, UserId user, Change change, QString reaction)
{
    return post<bool>([this, conversation, id, user, change, reaction] {
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        if (!chatAccess(QSqlDatabase::database(m_connectionName,false),conversation,user,change != MarkRead,nullptr,change==React))
            return false;
        q.prepare("SELECT 1 FROM cleared_chats WHERE user_id=? AND conversation_id=? AND through_id>=?");
        for (auto key : {qint64(user),qint64(conversation),qint64(id)}) q.addBindValue(key);
        if (!q.exec() || q.next()) return false;
        q.finish();
        auto db=QSqlDatabase::database(m_connectionName,false);
        if (change==Delete) {
            if (!id || !user || !db.transaction()) return false;
            if (!archiveMessages(db,conversation,id,user)) { db.rollback(); return false; }
            // Start the grace period at deletion, even for a very old upload.
            q.prepare("UPDATE files SET orphan_ms=? WHERE file_id=(SELECT file_id FROM messages WHERE id=?) "
                      "AND NOT EXISTS (SELECT 1 FROM messages m WHERE m.file_id=files.file_id AND m.id<>?)");
            q.addBindValue(QDateTime::currentMSecsSinceEpoch());
            q.addBindValue(qint64(id));
            q.addBindValue(qint64(id));
            if (!q.exec()) { db.rollback(); return false; }
            q.finish();
        }
        switch (change) {
        case Edit:
            if (reaction.trimmed().isEmpty() || reaction.toUtf8().size()>8192) return false;
            q.prepare("UPDATE messages SET text=?,edited=1 WHERE conversation_id=? AND id=? "
                      "AND recipient=0 AND deleted=0 AND from_user=? AND transfer_kind='' AND file_id IS NULL");
            q.addBindValue(reaction);
            break;
        case React:
            if (reaction.isEmpty()) {
                q.prepare("DELETE FROM reactions WHERE user_id=? AND message_id IN "
                          "(SELECT id FROM messages WHERE conversation_id=? AND id=? AND recipient=0 AND deleted=0)");
                q.addBindValue(qint64(user));
            } else {
                q.prepare("INSERT INTO reactions (user_id,emoji,message_id) SELECT ?,?,id FROM messages "
                          "WHERE conversation_id=? AND id=? AND recipient=0 AND deleted=0 "
                          "ON CONFLICT(message_id,user_id) DO UPDATE SET emoji=excluded.emoji");
                q.addBindValue(qint64(user));
                q.addBindValue(reaction);
            }
            break;
        case MarkRead:
            q.prepare("INSERT INTO chat_reads (user_id,conversation_id,last_seen) "
                      "SELECT ?,conversation_id,id FROM messages WHERE conversation_id=? AND id=? "
                      "ON CONFLICT(conversation_id,user_id) DO UPDATE SET last_seen=excluded.last_seen "
                      "WHERE chat_reads.last_seen<excluded.last_seen");
            q.addBindValue(qint64(user));
            break;
        case Delete:
            q.prepare("UPDATE messages SET text=NULL,file_id=NULL,reply_to=NULL,pinned=0,deleted=1 "
                      "WHERE conversation_id=? AND id=? AND recipient=0 AND deleted=0 AND from_user=?");
            break;
        default:
            if (change==Pin) {
                q.prepare("SELECT 1 FROM (SELECT CASE WHEN u.service='news' THEN -1 WHEN w.until_ms>? "
                          "THEN p.pins_premium ELSE p.pins_free END AS cap,u.id FROM users u "
                          "JOIN plan_price p ON p.id=1 LEFT JOIN wallets w ON w.uid=u.id WHERE u.id=?) plan "
                          "WHERE plan.cap<0 OR (SELECT count(*) FROM messages m "
                          "LEFT JOIN cleared_chats c ON c.user_id=m.pinned_by AND c.conversation_id=m.conversation_id "
                          "WHERE m.conversation_id=? AND m.pinned_by=plan.id AND m.pinned=1 AND m.deleted=0 "
                          "AND m.id>coalesce(c.through_id,0))<plan.cap");
                q.addBindValue(QDateTime::currentMSecsSinceEpoch());
                q.addBindValue(qint64(user));
                q.addBindValue(qint64(conversation));
                if (!q.exec() || !q.next()) return false;
                q.finish();
            }
            q.prepare("UPDATE messages SET pinned=?,pinned_by=?,pin_rank=-1 WHERE conversation_id=? AND id=? AND recipient=0 AND deleted=0"
                      + QString(change==Pin ? " AND pinned=0" : ""));
            q.addBindValue(int(change == Pin));
            q.addBindValue(change==Pin ? qint64(user) : 0LL);
        }
        q.addBindValue(qint64(conversation));
        q.addBindValue(qint64(id));
        if (change == Delete || change == Edit) q.addBindValue(qint64(user));
        const bool changed=q.exec() && q.numRowsAffected()>0;
        q.finish();
        if (change==Delete && (!changed || !db.commit())) { db.rollback(); return false; }
        if (changed) Q_EMIT messageChanged(conversation);
        return changed;
    });
}

QFuture<MessageRecord> StorageManager::saveMessage(const MessageRecord &message)
{
    return post<MessageRecord>([this, message]() -> MessageRecord {
        MessageRecord saved = message;
        if (saved.timestampMs == 0)
            saved.timestampMs = QDateTime::currentMSecsSinceEpoch();

        QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);

        // Check again on the serialized DB worker so revocation cannot race an insert.
        if (!chatAccess(db,saved.conversationId,saved.fromUser,true,&saved.spaceTitle)) return MessageRecord{};
        if (saved.transferKind=="huddle") {
            QSqlQuery group(db);
            group.prepare("SELECT id FROM conversations WHERE id=? AND kind=?");
            group.addBindValue(qint64(saved.conversationId));
            group.addBindValue(int(ConversationRecord::Kind::Group));
            if (!group.exec() || !group.next()) return MessageRecord{};
        }
        if (saved.replyTo) {
            QSqlQuery parent(db);
            parent.prepare("SELECT coalesce(nullif(m.text,''),f.name) FROM messages m LEFT JOIN files f ON f.file_id=m.file_id "
                           "WHERE m.id=? AND m.conversation_id=? AND m.deleted=0 AND m.recipient=0 "
                           "AND NOT EXISTS (SELECT 1 FROM cleared_chats h WHERE h.conversation_id=m.conversation_id AND h.through_id>=m.id)");
            parent.addBindValue(qint64(saved.replyTo));
            parent.addBindValue(qint64(saved.conversationId));
            if (!parent.exec() || !parent.next()) return MessageRecord{};
            saved.replyPreview = parent.value(0).toString().left(120);
        }
        // Idempotent send: same client_msg_id from the same user in the same conversation.
        if (!saved.clientMsgId.isEmpty()) {
            QSqlQuery find(db);
            find.prepare(QStringLiteral(
                "SELECT id, conversation_id, from_user, client_msg_id, text, file_id, timestamp_ms "
                "FROM messages WHERE conversation_id = ? AND from_user = ? AND client_msg_id = ?"));
            find.addBindValue(qint64(saved.conversationId));
            find.addBindValue(qint64(saved.fromUser));
            find.addBindValue(saved.clientMsgId);
            if (find.exec() && find.next()) {
                saved.replay = true;
                saved.id = find.value(0).toULongLong();
                saved.conversationId = find.value(1).toULongLong();
                saved.fromUser = find.value(2).toULongLong();
                saved.clientMsgId = find.value(3).toString();
                saved.text = find.value(4).toString();
                saved.fileId = find.value(5).toString();
                saved.timestampMs = find.value(6).toLongLong();
                return saved;
            }
        }

        if (!db.transaction()) return MessageRecord{};
        // The idempotency check above precedes billing. Charge only committed messages.
        const bool admin=adminChat(db,saved.fromUser,saved.conversationId);
        bool allowed=admin || saved.text.isEmpty() || accounts::meter(db,saved.fromUser,"messages",1,saved.text.toUtf8().size());
        if (!saved.fileId.isEmpty()) {
            QSqlQuery file(db);
            file.prepare("SELECT f.mime,f.size,a.room FROM files f LEFT JOIN admin_uploads a ON a.file_id=f.file_id WHERE f.file_id=?");
            file.addBindValue(saved.fileId);
            if (!file.exec() || !file.next()) {
                db.rollback();
                saved.error=tr("This file is no longer available. Upload it again.");
                return saved;
            } else {
                // A free admin upload cannot be redirected to a different chat.
                if (!file.value(2).isNull() && file.value(2).toULongLong()!=saved.conversationId) allowed=false;
                // A completing upload can consume the last available byte.
                // Reposting an existing attachment still needs an active allowance.
                if (!admin && saved.text.isEmpty()) {
                    QSqlQuery prior(db);
                    prior.prepare("SELECT 1 FROM messages WHERE file_id=? LIMIT 1");
                    prior.addBindValue(saved.fileId);
                    if (!prior.exec() || (prior.next() && !accounts::meter(db,saved.fromUser,accounts::attachmentTraffic(file.value(0).toString()),0,0,true))) allowed=false;
                }
                if (!admin && file.value(0).toString().startsWith("image/"))
                    allowed=allowed && accounts::meter(db,saved.fromUser,"images",1,file.value(1).toLongLong());
            }
        }
        if (!allowed) {
            db.rollback();
            MessageRecord denied;
            denied.error=tr("Network allowance reached. Open Wallet to reset it or contact Admin.");
            return denied;
        }
        QSqlQuery q(db);
        q.prepare(QStringLiteral(
            "INSERT INTO messages (conversation_id, from_user, client_msg_id, text, file_id, timestamp_ms, reply_to, transfer_kind) "
            "VALUES (?, ?, ?, ?, ?, ?, ?, ?) RETURNING id"));
        q.addBindValue(qint64(saved.conversationId));
        q.addBindValue(qint64(saved.fromUser));
        q.addBindValue(saved.clientMsgId.isEmpty() ? QVariant() : saved.clientMsgId);
        q.addBindValue(saved.text);
        q.addBindValue(saved.fileId.isEmpty() ? QVariant() : saved.fileId);
        q.addBindValue(saved.timestampMs);
        q.addBindValue(qint64(saved.replyTo));
        q.addBindValue(saved.transferKind.isEmpty() ? QStringLiteral("") : saved.transferKind);
        if (!q.exec()) {
            qCWarning(lcStorage) << "saveMessage failed:" << q.lastError().text();
            db.rollback();
            return MessageRecord{};
        }
        if (!q.next()) { db.rollback(); return MessageRecord{}; }
        saved.id = q.value(0).toULongLong();
        q.finish();
        if (!saved.fileId.isEmpty()) {
            q.prepare("UPDATE files SET orphan_ms=0 WHERE file_id=? AND complete=1 AND owner=?");
            q.addBindValue(saved.fileId);
            q.addBindValue(qint64(saved.fromUser));
            if (!q.exec() || q.numRowsAffected()!=1) { db.rollback(); return MessageRecord{}; }
        }
        if (!db.commit()) { db.rollback(); return MessageRecord{}; }
        return saved;
    });
}

QFuture<QList<proto::PinPreview>> StorageManager::pins(ConversationId room,UserId viewer,MessageId before)
{
    return post<QList<proto::PinPreview>>([this,room,viewer,before] {
        QList<proto::PinPreview> result;
        const auto db=QSqlDatabase::database(m_connectionName,false);
        if (!chatAccess(db,room,viewer,false)) return result;
        QSqlQuery q(db);
        q.prepare("SELECT m.id,m.pinned_by,substr(coalesce(nullif(m.text,''),f.name),1,120) FROM messages m "
                  "LEFT JOIN files f ON f.file_id=m.file_id LEFT JOIN cleared_chats h ON h.conversation_id=m.conversation_id AND h.user_id=? "
                  "WHERE m.conversation_id=? AND m.id>coalesce(h.through_id,0) AND m.id<? AND m.pinned=1 "
                  "AND m.recipient=0 AND m.deleted=0 ORDER BY m.id DESC LIMIT 101");
        q.addBindValue(qint64(viewer));
        q.addBindValue(qint64(room));
        q.addBindValue(before ? qint64(before) : std::numeric_limits<qint64>::max());
        if (q.exec()) while (q.next()) {
            proto::PinPreview item;
            item.set_id(q.value(0).toULongLong());
            item.set_pinned_by(q.value(1).toULongLong());
            item.set_preview(q.value(2).toString().simplified().toStdString());
            result.append(item);
        }
        return result;
    });
}

QFuture<QVariantMap> StorageManager::coinStats(qint64 since,int days)
{
    return post<QVariantMap>([this,since,days] {
        auto db=QSqlDatabase::database(m_connectionName,false);
        QSqlQuery q(db);
        if (!q.exec("SELECT coalesce(sum(credits),0) FROM wallets") || !q.next()) return QVariantMap{};
        const qint64 current=q.value(0).toLongLong();
        q.finish();
        // Keep the same local-time buckets on SQLite and PostgreSQL. Each
        // transfer has two matching entries. Only its fee reduces circulation.
        QSqlQuery history(db);
        history.setForwardOnly(true);
        history.prepare("SELECT stamp,delta,reason FROM credit_log WHERE stamp>=?");
        history.addBindValue(since);
        if (!history.exec()) { qCWarning(lcStorage)<<history.lastError(); return QVariantMap{}; }
        using Bucket=QMap<QString,qint64>;
        QMap<QString,Bucket> series;
        Bucket totals;
        const auto format=days==1 ? "yyyyMMddHH" : days==7 || days==30 ? "yyyyMMdd" : "yyyyMM";
        while (history.next()) {
            const auto period=QDateTime::fromMSecsSinceEpoch(history.value(0).toLongLong()).toString(format);
            const auto delta=history.value(1).toLongLong();
            const auto reason=history.value(2).toString();
            auto &row=series[period];
            row["net"]+=delta;
            QString key;
            if (reason=="Administrator credit") key="issued";
            else if (reason=="Transfer fee") key="fees";
            else if (reason.startsWith("Premium")) key="premium";
            else if (reason.startsWith("Bought ") || reason.startsWith("Sold ")) key="gifts";
            else if (reason=="Network allowance reset") key="resets";
            else continue;
            const bool issued=key=="issued";
            row[key]+=issued ? delta : -delta;
            totals[key]+=issued ? delta : -delta;
            if (!issued) { row["spent"]-=delta; totals["spent"]-=delta; }
        }
        auto amounts=[](const Bucket &bucket) {
            QVariantMap values;
            for (const auto key:{"issued","spent","fees","premium","gifts","resets","net"})
                values[key]=bucket.value(key)/100.;
            return values;
        };
        auto stats=amounts(totals);
        stats["circulation"]=current/100.;
        QVariantMap periods;
        for (auto it=series.cbegin();it!=series.cend();++it) periods[it.key()]=amounts(it.value());
        stats["periods"]=periods;
        return stats;
    });
}

QFuture<QVariantMap> StorageManager::messageDates(ConversationId conversation,UserId viewer,const QByteArray &timezone)
{
    return post<QVariantMap>([this,conversation,viewer,timezone] {
        QTimeZone zone(timezone);
        if (!zone.isValid()) zone=QTimeZone::utc();
        QSqlQuery q(QSqlDatabase::database(m_connectionName,false));
        q.setForwardOnly(true);
        q.prepare(R"(SELECT m.id,m.timestamp_ms FROM messages m LEFT JOIN cleared_chats h
            ON h.user_id=? AND h.conversation_id=m.conversation_id WHERE m.conversation_id=?
            AND m.deleted=0 AND (m.recipient=0 OR m.recipient=?) AND m.id>coalesce(h.through_id,0) ORDER BY m.id)");
        q.addBindValue(qint64(viewer));
        q.addBindValue(qint64(conversation));
        q.addBindValue(qint64(viewer));
        QVariantMap days;
        if (!q.exec()) { qCWarning(lcStorage)<<q.lastError(); return days; }
        qint64 from=0,to=0;
        while (q.next()) {
            const auto stamp=q.value(1).toLongLong();
            if (stamp>=from && stamp<to) continue;
            const auto date=QDateTime::fromMSecsSinceEpoch(stamp,zone).date();
            from=date.startOfDay(zone).toMSecsSinceEpoch();
            to=date.addDays(1).startOfDay(zone).toMSecsSinceEpoch();
            const auto key=date.toString(Qt::ISODate);
            if (!days.contains(key)) days[key]=q.value(0);
        }
        return days;
    });
}

QFuture<QList<MessageRecord>> StorageManager::history(ConversationId conversation, MessageId before, int limit, UserId viewer, bool newer, MessageId thread)
{
    return post<QList<MessageRecord>>([this, conversation, before, limit, viewer, newer, thread] {
        QList<MessageRecord> newestFirst;
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        const QString prefix=thread ? QStringLiteral(R"(WITH RECURSIVE replies(id) AS (
            SELECT id FROM messages WHERE id=? AND conversation_id=? AND (recipient=0 OR recipient=?)
              AND id>coalesce((SELECT through_id FROM cleared_chats WHERE user_id=? AND conversation_id=?),0)
            UNION ALL SELECT child.id FROM messages child JOIN replies ON child.reply_to=replies.id
              WHERE child.conversation_id=? AND child.id>replies.id AND (child.recipient=0 OR child.recipient=?)
        ))") : QString();
        q.prepare(prefix+QStringLiteral(R"(
            SELECT m.id, m.conversation_id, m.from_user, m.client_msg_id, m.text, m.file_id, m.timestamp_ms,
                   m.reply_to, m.pinned, m.deleted, substr(coalesce(nullif(p.text,''),f.name),1,120),
                   EXISTS(SELECT 1 FROM chat_reads r WHERE r.conversation_id=m.conversation_id
                          AND r.user_id<>m.from_user AND r.last_seen>=m.id), author.display_name,m.edited,m.transfer_kind
              FROM messages m JOIN users author ON author.id=m.from_user
              LEFT JOIN cleared_chats h ON h.user_id=? AND h.conversation_id=m.conversation_id
              LEFT JOIN messages p ON p.id=m.reply_to AND p.recipient=0 AND p.deleted=0 AND p.id>coalesce(h.through_id,0)
              LEFT JOIN files f ON f.file_id=p.file_id
             WHERE (m.recipient=0 OR m.recipient=?) AND m.conversation_id=? AND m.id>coalesce(h.through_id,0) AND m.id %1 ? %3 ORDER BY m.id %2 LIMIT ?)")
                  .arg(newer ? ">" : "<",newer ? "ASC" : "DESC",thread ? "AND m.id IN (SELECT id FROM replies)" : ""));
        if (thread) {
            for (qint64 id : {qint64(thread),qint64(conversation),qint64(viewer),qint64(viewer),qint64(conversation),qint64(conversation),qint64(viewer)})
                q.addBindValue(id);
        }
        q.addBindValue(qint64(viewer));
        q.addBindValue(qint64(viewer));
        q.addBindValue(qint64(conversation));
        q.addBindValue(before ? qint64(before) : std::numeric_limits<qint64>::max());
        q.addBindValue(limit);
        if (!q.exec()) {
            qCWarning(lcStorage) << "history failed:" << q.lastError().text();
            return QList<MessageRecord>{};
        }
        while (q.next()) {
            MessageRecord m;
            m.id = q.value(0).toULongLong();
            m.conversationId = q.value(1).toULongLong();
            m.fromUser = q.value(2).toULongLong();
            m.clientMsgId = q.value(3).toString();
            m.text = q.value(4).toString();
            m.fileId = q.value(5).toString();
            m.timestampMs = q.value(6).toLongLong();
            m.replyTo = q.value(7).toULongLong();
            m.pinned = q.value(8).toBool();
            m.edited = q.value(13).toBool();
            m.transferKind=q.value(14).toString();
            m.deleted = q.value(9).toBool();
            m.replyPreview = q.value(10).toString();
            m.seen = q.value(11).toBool();
            m.fromName = q.value(12).toString();
            newestFirst.append(m);
        }

        if (!newestFirst.isEmpty()) {
            QHash<MessageId,int> rows;
            for (int i = 0; i < newestFirst.size(); ++i) rows.insert(newestFirst.at(i).id,i);
            q.prepare("SELECT r.message_id,r.user_id,r.emoji,u.display_name FROM reactions r JOIN users u ON u.id=r.user_id JOIN messages m ON m.id=r.message_id "
                      "WHERE m.conversation_id=? AND m.deleted=0 AND m.id BETWEEN ? AND ?");
            q.addBindValue(qint64(conversation));
            q.addBindValue(qint64(newestFirst.last().id));
            q.addBindValue(qint64(newestFirst.first().id));
            if (q.exec()) while (q.next()) {
                const int row = rows.value(q.value(0).toULongLong(),-1);
                if (row >= 0) {
                    const auto actor=q.value(1).toULongLong();
                    newestFirst[row].reactions.insert(actor,q.value(2).toString());
                    newestFirst[row].reactionNames.insert(actor,q.value(3).toString());
                }
            }
        }
        if (newer) return newestFirst;
        QList<MessageRecord> oldestFirst;
        oldestFirst.reserve(newestFirst.size());
        for (auto it = newestFirst.crbegin(); it != newestFirst.crend(); ++it)
            oldestFirst.append(*it);
        return oldestFirst;
    });
}

namespace {

FileRecord readFile(const QSqlQuery &q)
{
    FileRecord file;
    file.fileId = q.value(0).toString();
    file.name = q.value(1).toString();
    file.mime = q.value(2).toString();
    file.sha256 = q.value(3).toString();
    file.blobPath = q.value(4).toString();
    file.size = q.value(5).toULongLong();
    file.received = q.value(6).toULongLong();
    file.owner = q.value(7).toULongLong();
    file.complete = q.value(8).toBool();
    file.createdMs = q.value(9).toLongLong();
    return file;
}

constexpr auto kFileColumns =
    "file_id, name, mime, sha256, blob_path, size, received, owner, complete, created_ms";

} // namespace

QFuture<bool> StorageManager::canReadFile(const QString &fileId, UserId user)
{
    return post<bool>([this, fileId, user] {
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        q.prepare("SELECT 1 FROM messages m JOIN conversation_members c "
                  "ON c.conversation_id=m.conversation_id LEFT JOIN chat_spaces s ON s.conversation_id=c.conversation_id "
                  "LEFT JOIN cleared_chats h ON h.user_id=c.user_id AND h.conversation_id=c.conversation_id "
                  "WHERE m.file_id=? AND c.user_id=? AND m.deleted=0 AND m.id>coalesce(h.through_id,0) AND coalesce(s.archived,0)=0 LIMIT 1");
        q.addBindValue(fileId);
        q.addBindValue(qint64(user));
        return q.exec() && q.next();
    });
}

QString StorageManager::defaultAttachmentRoot() const
{
    return m_databasePath.isEmpty() ? QString() : QFileInfo(m_databasePath).absoluteDir().filePath("blobs");
}

QFuture<QString> StorageManager::attachmentRoot(qint64 size,QString hash)
{
    return post<QString>([this,size,hash] {
        const auto root=defaultAttachmentRoot();
        return attachments::selectFolder(QSqlDatabase::database(m_connectionName,false),root,size,hash);
    });
}

QFuture<QString> StorageManager::setAttachmentFolder(QString path,qint64 quota,bool create)
{
    return post<QString>([this,path,quota,create] {
        const auto root=defaultAttachmentRoot();
        return attachments::setFolder(QSqlDatabase::database(m_connectionName,false),root,path,quota,create);
    });
}

QFuture<qint64> StorageManager::storageLimit(UserId owner)
{
    return post<qint64>([this,owner] {
        return attachments::limit(QSqlDatabase::database(m_connectionName,false),owner);
    });
}

QFuture<QVariantList> StorageManager::attachmentVolumes()
{
    return post<QVariantList>([this] {
        return attachments::volumes(QSqlDatabase::database(m_connectionName,false),defaultAttachmentRoot());
    });
}

QFuture<QVariantMap> StorageManager::storageReport(Cleanup mode,qint64 nowMs)
{
    return post<QVariantMap>([this,mode,nowMs] {
        const auto root=defaultAttachmentRoot();
        return attachments::report(QSqlDatabase::database(m_connectionName,false),root,*this,mode,
                                   nowMs>0 ? nowMs : QDateTime::currentMSecsSinceEpoch());
    });
}

QFuture<bool> StorageManager::saveFile(const FileRecord &file,bool bill)
{
    return post<bool>([this,file,bill] {
        const auto db=QSqlDatabase::database(m_connectionName,false);
        if (file.adminRoom && !adminChat(db,file.owner,file.adminRoom)) return false;
        const auto root=defaultAttachmentRoot();
        return attachments::save(db,root,*this,file,bill);
    });
}

QFuture<std::optional<FileRecord>> StorageManager::fileById(const QString &fileId)
{
    return post<std::optional<FileRecord>>([this, fileId]() -> std::optional<FileRecord> {
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        q.prepare(QStringLiteral("SELECT %1 FROM files WHERE file_id = ?").arg(kFileColumns));
        q.addBindValue(fileId);
        if (!q.exec()) {
            qCWarning(lcStorage) << "fileById failed:" << q.lastError().text();
            return std::nullopt;
        }
        if (!q.next())
            return std::nullopt;
        return readFile(q);
    });
}

QFuture<std::optional<FileRecord>> StorageManager::fileBySha(const QString &sha256)
{
    return post<std::optional<FileRecord>>([this, sha256]() -> std::optional<FileRecord> {
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        // Prefer a complete blob for dedup.
        q.prepare(QStringLiteral(
            "SELECT %1 FROM files WHERE sha256 = ? ORDER BY complete DESC, created_ms ASC LIMIT 1")
                      .arg(kFileColumns));
        q.addBindValue(sha256);
        if (!q.exec()) {
            qCWarning(lcStorage) << "fileBySha failed:" << q.lastError().text();
            return std::nullopt;
        }
        if (!q.next())
            return std::nullopt;
        return readFile(q);
    });
}

QFuture<bool> StorageManager::updateFileProgress(const QString &fileId, quint64 received, bool complete)
{
    return post<bool>([this, fileId, received, complete] {
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        q.prepare(QStringLiteral(
            "UPDATE files SET received = ?, complete = ? WHERE file_id = ?"));
        q.addBindValue(qint64(received));
        q.addBindValue(complete ? 1 : 0);
        q.addBindValue(fileId);
        if (!q.exec()) {
            qCWarning(lcStorage) << "updateFileProgress failed:" << q.lastError().text();
            return false;
        }
        return q.numRowsAffected() > 0;
    });
}

QFuture<bool> StorageManager::saveMeeting(const MeetingRecord &meeting)
{
    return post<bool>([this, meeting] {
        if (meeting.meetingId.isEmpty() || meeting.code.isEmpty())
            return false;
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        q.prepare(QStringLiteral(
            R"(INSERT INTO meetings (meeting_id, code, title, host, conversation_id, active, created_ms, ephemeral)
               VALUES (?, ?, ?, ?, ?, ?, ?, ?)
               ON CONFLICT(meeting_id) DO UPDATE SET
                 code = excluded.code,
                 title = excluded.title,
                 host = excluded.host,
                 conversation_id = excluded.conversation_id,
                 active = excluded.active)"));
        q.addBindValue(meeting.meetingId);
        q.addBindValue(meeting.code);
        q.addBindValue(meeting.title);
        q.addBindValue(qint64(meeting.host));
        q.addBindValue(meeting.conversationId ? qint64(meeting.conversationId)
                                              : QVariant());
        q.addBindValue(meeting.active ? 1 : 0);
        q.addBindValue(meeting.createdMs > 0 ? meeting.createdMs
                                             : QDateTime::currentMSecsSinceEpoch());
        q.addBindValue(m_meetingScope);
        if (!q.exec()) {
            qCWarning(lcStorage) << "saveMeeting failed:" << q.lastError().text();
            return false;
        }
        return true;
    });
}

QFuture<std::optional<MeetingRecord>> StorageManager::meetingByCode(const QString &code)
{
    return post<std::optional<MeetingRecord>>([this, code]() -> std::optional<MeetingRecord> {
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        q.prepare(QStringLiteral(
            R"(SELECT meeting_id, code, title, host, conversation_id, active, created_ms
               FROM meetings WHERE lower(code) = lower(?) AND active = 1)"));
        q.addBindValue(code.trimmed());
        if (!q.exec() || !q.next())
            return std::nullopt;
        MeetingRecord m;
        m.meetingId = q.value(0).toString();
        m.code = q.value(1).toString();
        m.title = q.value(2).toString();
        m.host = q.value(3).toULongLong();
        m.conversationId = q.value(4).toULongLong();
        m.active = q.value(5).toInt() != 0;
        m.createdMs = q.value(6).toLongLong();
        return m;
    });
}

QFuture<std::optional<MeetingRecord>> StorageManager::meetingById(const QString &meetingId)
{
    return post<std::optional<MeetingRecord>>([this, meetingId]() -> std::optional<MeetingRecord> {
        QSqlQuery q(QSqlDatabase::database(m_connectionName, false));
        q.prepare(QStringLiteral(
            R"(SELECT meeting_id, code, title, host, conversation_id, active, created_ms
               FROM meetings WHERE meeting_id = ?)"));
        q.addBindValue(meetingId);
        if (!q.exec() || !q.next())
            return std::nullopt;
        MeetingRecord m;
        m.meetingId = q.value(0).toString();
        m.code = q.value(1).toString();
        m.title = q.value(2).toString();
        m.host = q.value(3).toULongLong();
        m.conversationId = q.value(4).toULongLong();
        m.active = q.value(5).toInt() != 0;
        m.createdMs = q.value(6).toLongLong();
        return m;
    });
}

QFuture<bool> StorageManager::leaveMeetingChat(ConversationId conversation,UserId user)
{
    return post<bool>([this,conversation,user] {
        QSqlQuery q(QSqlDatabase::database(m_connectionName,false));
        q.prepare("DELETE FROM conversation_members WHERE conversation_id=? AND user_id=? "
                  "AND EXISTS (SELECT 1 FROM meetings WHERE conversation_id=?)");
        q.addBindValue(qint64(conversation));
        q.addBindValue(qint64(user));
        q.addBindValue(qint64(conversation));
        return q.exec();
    });
}

QFuture<bool> StorageManager::closeMeeting(const QString &meetingId)
{
    return post<bool>([this,meetingId] {
        return attachments::endMeeting(QSqlDatabase::database(m_connectionName,false),
                                       defaultAttachmentRoot(),*this,meetingId);
    });
}

QFuture<bool> StorageManager::clearTemporaryMeetings()
{
    return post<bool>([this] {
        const auto db=QSqlDatabase::database(m_connectionName,false);
        QSqlQuery q(db);
        q.prepare("SELECT meeting_id FROM meetings WHERE ephemeral=?");
        q.addBindValue(m_meetingScope);
        if (!q.exec()) return false;
        QStringList ids;
        while (q.next()) ids.append(q.value(0).toString());
        q.finish();
        for (const auto &id:ids)
            if (!attachments::endMeeting(db,defaultAttachmentRoot(),*this,id)) return false;
        return true;
    });
}

bool StorageManager::openDatabase()
{
    if (m_database.postgres) {
        auto db = QSqlDatabase::addDatabase("QPSQL", m_connectionName);
        db.setHostName(m_database.host);
        db.setPort(m_database.port);
        db.setDatabaseName(m_database.name);
        db.setConnectOptions(m_database.verifyTls ? "connect_timeout=5;sslmode=verify-full"
                                                  : "connect_timeout=5;sslmode=prefer");
        if (!db.open(m_database.user, m_database.password)) {
            // libpq can omit SQLSTATE for connection failures. Log a useful
            // category without leaking connection strings or credentials.
            const auto failure = db.lastError();
            const QString error = failure.text().toLower();
            if (!db.isValid())
                m_schemaStatus = tr("PostgreSQL driver unavailable. Check QPSQL and libpq.");
            else if (error.contains("password") || failure.nativeErrorCode() == "28P01")
                m_schemaStatus = tr("PostgreSQL requires a valid password for this user. Enter it again or check pgpass.conf.");
            else if (error.contains("certificate") || error.contains("ssl") || error.contains("tls "))
                m_schemaStatus = tr("PostgreSQL TLS handshake failed. Check the server certificate, host name and TLS settings.");
            else if (error.contains("refused") || error.contains("timeout") || error.contains("timed out"))
                m_schemaStatus = tr("Cannot reach PostgreSQL. Check that the service is listening on the configured host and port.");
            else if (error.contains("translate host") || error.contains("resolve host"))
                m_schemaStatus = tr("Cannot resolve the PostgreSQL host name. Check the host and DNS settings.");
            else if (failure.nativeErrorCode() == "3D000" || (error.contains("database") && error.contains("does not exist")))
                m_schemaStatus = tr("PostgreSQL database not found. Check its name or initialize the database.");
            else
                m_schemaStatus = tr("PostgreSQL connection failed. Check host, port, database, user and TLS settings.");
            qCWarning(lcStorage).noquote() << m_schemaStatus;
            return false;
        }
        QSqlQuery q(db);
        return q.exec("SET search_path TO qtmeet") && q.exec("SELECT 1") && q.next();
    }
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connectionName);
    db.setDatabaseName(m_databasePath);
    if (!db.open()) {
        qCCritical(lcStorage) << "Cannot open database" << m_databasePath << db.lastError().text();
        return false;
    }

    QSqlQuery q(db);
    const char *pragmas[] = {
        "PRAGMA journal_mode=WAL",
        "PRAGMA synchronous=NORMAL",
        "PRAGMA foreign_keys=ON",
        "PRAGMA busy_timeout=5000",
    };
    for (const char *pragma : pragmas) {
        if (!q.exec(QString::fromLatin1(pragma))) {
            qCCritical(lcStorage) << pragma << "failed:" << q.lastError().text();
            return false;
        }
    }
    qCInfo(lcStorage) << "Opened database" << m_databasePath;
    return true;
}

namespace {
// Append new steps here. Never reuse a version number or edit an applied step.
// This is the complete path for both a clean install and every supported upgrade.
struct Migration {
    int version;
    QString name;
    QStringList sql;
};

QList<Migration> migrations(bool pg)
{
    QList<Migration> steps;
    steps.append({1, "Core tables", {
        QStringLiteral(R"(CREATE TABLE users (
            id            INTEGER PRIMARY KEY AUTOINCREMENT,
            username      TEXT    NOT NULL UNIQUE COLLATE NOCASE,
            display_name  TEXT    NOT NULL,
            password_hash BLOB    NOT NULL,
            salt          BLOB    NOT NULL,
            created_ms    INTEGER NOT NULL))"),
        QStringLiteral("CREATE INDEX idx_users_display_name ON users(display_name COLLATE NOCASE)"),

        QStringLiteral(R"(CREATE TABLE conversations (
            id         INTEGER PRIMARY KEY AUTOINCREMENT,
            kind       INTEGER NOT NULL,
            direct_key TEXT    UNIQUE,
            created_ms INTEGER NOT NULL))"),

        QStringLiteral(R"(CREATE TABLE conversation_members (
            conversation_id INTEGER NOT NULL REFERENCES conversations(id) ON DELETE CASCADE,
            user_id         INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
            PRIMARY KEY (conversation_id, user_id)))"),
        QStringLiteral("CREATE INDEX idx_members_user ON conversation_members(user_id)"),

        QStringLiteral(R"(CREATE TABLE messages (
            id              INTEGER PRIMARY KEY AUTOINCREMENT,
            conversation_id INTEGER NOT NULL REFERENCES conversations(id) ON DELETE CASCADE,
            from_user       INTEGER NOT NULL REFERENCES users(id),
            client_msg_id   TEXT,
            text            TEXT,
            file_id         TEXT,
            timestamp_ms    INTEGER NOT NULL))"),
        QStringLiteral("CREATE INDEX idx_messages_conversation ON messages(conversation_id, id)"),

        QStringLiteral(R"(CREATE TABLE files (
            file_id    TEXT    PRIMARY KEY,
            name       TEXT    NOT NULL,
            mime       TEXT,
            sha256     TEXT,
            blob_path  TEXT,
            size       INTEGER NOT NULL,
            received   INTEGER NOT NULL DEFAULT 0,
            owner      INTEGER REFERENCES users(id),
            complete   INTEGER NOT NULL DEFAULT 0,
            created_ms INTEGER NOT NULL))"),
        QStringLiteral("CREATE INDEX idx_files_sha ON files(sha256)"),

        QStringLiteral(R"(CREATE TABLE meetings (
            meeting_id      TEXT    PRIMARY KEY,
            code            TEXT    NOT NULL UNIQUE,
            title           TEXT,
            host            INTEGER REFERENCES users(id),
            conversation_id INTEGER REFERENCES conversations(id),
            active          INTEGER NOT NULL DEFAULT 1,
            created_ms      INTEGER NOT NULL))"),

    }});
    if (pg) steps.last().sql << "CREATE UNIQUE INDEX users_folded_name ON users(lower(username))";
    steps.append({2, "User approval", {
        QStringLiteral("ALTER TABLE users ADD COLUMN approved INTEGER NOT NULL DEFAULT 1"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_messages_file ON messages(file_id) WHERE file_id IS NOT NULL")}});
    steps.append({3, "Replies and read receipts", {
        "ALTER TABLE messages ADD COLUMN reply_to BIGINT",
        "ALTER TABLE messages ADD COLUMN pinned INTEGER NOT NULL DEFAULT 0",
        "ALTER TABLE messages ADD COLUMN deleted INTEGER NOT NULL DEFAULT 0",
        "CREATE TABLE chat_reads (conversation_id BIGINT NOT NULL, user_id BIGINT NOT NULL, last_seen BIGINT NOT NULL, PRIMARY KEY(conversation_id,user_id))"}});
    steps.append({4, "Reactions", {
        "CREATE TABLE reactions (message_id BIGINT NOT NULL, user_id BIGINT NOT NULL, emoji TEXT NOT NULL, PRIMARY KEY(message_id,user_id))"}});
    steps.append({5, "Groups and channels", {
        "CREATE TABLE chat_spaces (conversation_id BIGINT PRIMARY KEY REFERENCES conversations(id) ON DELETE CASCADE, "
                      "title TEXT NOT NULL, owner_id BIGINT NOT NULL REFERENCES users(id), archived INTEGER NOT NULL DEFAULT 0)",
        "CREATE TABLE chat_applications (conversation_id BIGINT NOT NULL REFERENCES chat_spaces(conversation_id) ON DELETE CASCADE, "
                      "user_id BIGINT NOT NULL REFERENCES users(id), applied_ms BIGINT NOT NULL, PRIMARY KEY(conversation_id,user_id))",
        "CREATE TABLE chat_writers (conversation_id BIGINT NOT NULL REFERENCES chat_spaces(conversation_id) ON DELETE CASCADE, "
                      "user_id BIGINT NOT NULL REFERENCES users(id), PRIMARY KEY(conversation_id,user_id))"}});
    steps.append({6, "Service accounts", {
        "ALTER TABLE users ADD COLUMN service TEXT NOT NULL DEFAULT ''",
        "ALTER TABLE users ADD COLUMN restricted_until BIGINT NOT NULL DEFAULT 0",
        "ALTER TABLE users ADD COLUMN bot_hash TEXT",
        "CREATE UNIQUE INDEX idx_bot_hash ON users(bot_hash)",
        "ALTER TABLE chat_spaces ADD COLUMN departing INTEGER NOT NULL DEFAULT 0",
        "ALTER TABLE chat_spaces ADD COLUMN picture TEXT NOT NULL DEFAULT ''"}});
    steps.append({7, "Personal chats", {
        "ALTER TABLE users ADD COLUMN birthday TEXT NOT NULL DEFAULT ''",
        "CREATE TABLE blocked_peers (user_id BIGINT NOT NULL REFERENCES users(id), peer BIGINT NOT NULL REFERENCES users(id), PRIMARY KEY(user_id,peer))",
        "CREATE TABLE cleared_chats (user_id BIGINT NOT NULL REFERENCES users(id), conversation_id BIGINT NOT NULL REFERENCES conversations(id) ON DELETE CASCADE, through_id BIGINT NOT NULL, removed INTEGER NOT NULL, PRIMARY KEY(user_id,conversation_id))"}});
    steps.append({8, "Message audit", {
        "CREATE TABLE audit_deleted (message_id BIGINT PRIMARY KEY, conversation_id BIGINT NOT NULL, "
                      "author_id BIGINT NOT NULL, body TEXT, attachment TEXT, sent_ms BIGINT NOT NULL, deleted_ms BIGINT NOT NULL)",
        "CREATE INDEX idx_audit_chat ON audit_deleted(conversation_id,message_id)",
        "CREATE TABLE audit_rooms (conversation_id BIGINT PRIMARY KEY, kind INTEGER NOT NULL, title TEXT NOT NULL)",
        "CREATE INDEX idx_chat_clear ON cleared_chats(conversation_id,through_id)"}});
    steps.append({9, "Wallet and plans", accounts::schema()});
    steps.append({10, "Creation rights", {
        "ALTER TABLE users ADD COLUMN role_name TEXT NOT NULL DEFAULT ''",
        "ALTER TABLE users ADD COLUMN can_group INTEGER NOT NULL DEFAULT 1",
        "ALTER TABLE users ADD COLUMN can_channel INTEGER NOT NULL DEFAULT 1"}});
    steps.append({11, "Network allowances", {
        "ALTER TABLE plan_price ADD COLUMN monthly_bytes BIGINT NOT NULL DEFAULT 5000000000",
        "ALTER TABLE plan_price ADD COLUMN shared_mode INTEGER NOT NULL DEFAULT 1",
        "ALTER TABLE plan_price ADD COLUMN reset_price BIGINT NOT NULL DEFAULT 50",
        "ALTER TABLE plan_price ADD COLUMN free_mask INTEGER NOT NULL DEFAULT 0",
        "ALTER TABLE wallets ADD COLUMN cycle_start BIGINT NOT NULL DEFAULT 0",
        "CREATE TABLE admin_uploads(file_id TEXT PRIMARY KEY, room BIGINT NOT NULL)",
        "INSERT INTO free_limits(kind,unit) VALUES('channels',1),('chat_downloads',1)"}});
    steps.append({12, "Gift receipts", {
        "CREATE TABLE gift_receipts(id INTEGER PRIMARY KEY AUTOINCREMENT, owner_id BIGINT NOT NULL REFERENCES users(id),"
                      "sender_id BIGINT NOT NULL REFERENCES users(id),item BIGINT NOT NULL REFERENCES collectibles(id),"
                      "quantity BIGINT NOT NULL CHECK(quantity>0),received_ms BIGINT NOT NULL)",
        "CREATE INDEX gift_owner ON gift_receipts(owner_id,item,id)"}});
    steps.append({13, "Optional roles", {"UPDATE users SET role_name='' WHERE role_name='Member' AND service=''"}});
    if (pg) steps.last().sql << "ALTER TABLE users ALTER COLUMN role_name SET DEFAULT ''";
    steps.append({14, "Gift sender lookup", {"CREATE INDEX idx_gifts_sender ON gift_receipts(sender_id)"}});
    const auto now=QDateTime::currentMSecsSinceEpoch();
    steps.append({15, "Attachment quotas and retention", {
        "ALTER TABLE plan_price ADD COLUMN storage_free BIGINT NOT NULL DEFAULT 3000000000",
        "ALTER TABLE plan_price ADD COLUMN storage_premium BIGINT NOT NULL DEFAULT 15000000000",
        "ALTER TABLE plan_price ADD COLUMN meeting_days INTEGER NOT NULL DEFAULT 7",
        "ALTER TABLE plan_price ADD COLUMN grace_hours INTEGER NOT NULL DEFAULT 24",
        "ALTER TABLE plan_price ADD COLUMN cleanup_auto INTEGER NOT NULL DEFAULT 1",
        "UPDATE plan_price SET monthly_bytes=10000000000 WHERE monthly_bytes=5000000000",
        "ALTER TABLE meetings ADD COLUMN ended_ms BIGINT NOT NULL DEFAULT 0",
        QString("UPDATE meetings SET ended_ms=%1 WHERE active=0").arg(now),
        "CREATE INDEX idx_meeting_end ON meetings(active,ended_ms,conversation_id)",
        "ALTER TABLE files ADD COLUMN orphan_ms BIGINT NOT NULL DEFAULT 0",
        QString("UPDATE files SET orphan_ms=%1 WHERE NOT EXISTS (SELECT 1 FROM messages m WHERE m.file_id=files.file_id)").arg(now),
        "CREATE INDEX idx_files_orphan ON files(orphan_ms)",
        "CREATE INDEX idx_files_owner ON files(owner,sha256,created_ms)",
        "CREATE TABLE blob_cleanup(sha256 TEXT PRIMARY KEY, due_ms BIGINT NOT NULL)"
    }});
    steps.append({16, "Attachment folders and pin ownership", {
        "CREATE TABLE attachment_folders(path TEXT PRIMARY KEY,quota BIGINT NOT NULL,added_ms BIGINT NOT NULL)",
        "INSERT INTO attachment_folders VALUES('',-1,0)",
        "ALTER TABLE files ADD COLUMN folder TEXT NOT NULL DEFAULT ''",
        "CREATE INDEX idx_file_folder ON files(folder,sha256)",
        "ALTER TABLE messages ADD COLUMN pinned_by BIGINT NOT NULL DEFAULT 0",
        // Legacy pins have no recorded actor. Preserve them without charging the author.
        "CREATE INDEX idx_room_pins ON messages(conversation_id,pinned_by) WHERE pinned=1"
    }});
    steps.append({17, "Profiles, message edits and plan options", {
        "ALTER TABLE messages ADD COLUMN edited INTEGER NOT NULL DEFAULT 0",
        "ALTER TABLE messages ADD COLUMN transfer_kind TEXT NOT NULL DEFAULT ''",
        "ALTER TABLE users ADD COLUMN avatar TEXT NOT NULL DEFAULT ''",
        "ALTER TABLE users ADD COLUMN avatar_rev BIGINT NOT NULL DEFAULT 0",
        "ALTER TABLE chat_spaces ADD COLUMN handle TEXT NOT NULL DEFAULT ''",
        "ALTER TABLE chat_spaces ADD COLUMN hidden INTEGER NOT NULL DEFAULT 0",
        "CREATE UNIQUE INDEX idx_space_handle ON chat_spaces(handle) WHERE handle<>''",
        "CREATE TABLE chat_invites(conversation_id BIGINT REFERENCES conversations(id) ON DELETE CASCADE,"
            "user_id BIGINT REFERENCES users(id) ON DELETE CASCADE,PRIMARY KEY(conversation_id,user_id))",
        "ALTER TABLE plan_price ADD COLUMN pins_free INTEGER NOT NULL DEFAULT 3",
        "ALTER TABLE plan_price ADD COLUMN pins_premium INTEGER NOT NULL DEFAULT -1",
        "ALTER TABLE plan_price ADD COLUMN net_premium BIGINT NOT NULL DEFAULT -1",
        "ALTER TABLE plan_price ADD COLUMN badge_free INTEGER NOT NULL DEFAULT 0",
        "ALTER TABLE plan_price ADD COLUMN badge_premium INTEGER NOT NULL DEFAULT 1",
        "ALTER TABLE plan_price ADD COLUMN frame_premium INTEGER NOT NULL DEFAULT 1",
        "UPDATE attachment_folders SET quota=100000000000 WHERE path='' AND quota=-1"
    }});
    steps.append({18, "Chat activity, Premium renewals and gift pricing", {
        "ALTER TABLE users ADD COLUMN last_active_ms BIGINT NOT NULL DEFAULT 0",
        "ALTER TABLE wallets ADD COLUMN reminded_until BIGINT NOT NULL DEFAULT 0",
        "ALTER TABLE messages ADD COLUMN pin_rank INTEGER NOT NULL DEFAULT -1",
        "ALTER TABLE collectibles ADD COLUMN original_price BIGINT NOT NULL DEFAULT 0",
        "UPDATE collectibles SET original_price=coalesce((SELECT price FROM inventory WHERE seller=0 AND item=collectibles.id),0)",
        "CREATE INDEX idx_blocked_reverse ON blocked_peers(peer,user_id)"
    }});
    steps.append({19, "Client header announcement", {
        "ALTER TABLE plan_price ADD COLUMN announcement TEXT NOT NULL DEFAULT ''"
    }});
    steps.append({20, "Temporary meeting rooms and notice board", {
        "ALTER TABLE meetings ADD COLUMN ephemeral INTEGER NOT NULL DEFAULT 0",
        "ALTER TABLE files ADD COLUMN upload_room BIGINT NOT NULL DEFAULT 0",
        "CREATE INDEX idx_uploaded_room ON files(upload_room)",
        "CREATE TABLE notices(id TEXT PRIMARY KEY,title TEXT NOT NULL,body TEXT NOT NULL,attachments TEXT NOT NULL,updated_ms BIGINT NOT NULL)",
        "INSERT INTO notices SELECT 'legacy',announcement,'','[]',0 FROM plan_price WHERE announcement<>''"
    }});
    steps.append({21, "Peer credit transfer fee", {
        "ALTER TABLE plan_price ADD COLUMN credit_fee INTEGER NOT NULL DEFAULT 2"
    }});
    steps.append({22, "Fractional credits and profiles", {
        "UPDATE wallets SET credits=credits*100",
        "UPDATE credit_log SET delta=delta*100",
        "CREATE INDEX credit_stats ON credit_log(stamp)",
        "ALTER TABLE users ADD COLUMN organization TEXT NOT NULL DEFAULT ''",
        "ALTER TABLE users ADD COLUMN is_admin INTEGER NOT NULL DEFAULT 0",
        "CREATE INDEX thread_replies ON messages(conversation_id,reply_to,id)",
        "CREATE TABLE collections(id INTEGER PRIMARY KEY AUTOINCREMENT, owner_id BIGINT NOT NULL REFERENCES users(id), title TEXT NOT NULL, private INTEGER NOT NULL)",
        "CREATE TABLE collection_chats(collection_id BIGINT NOT NULL REFERENCES collections(id) ON DELETE CASCADE, chat_id BIGINT NOT NULL REFERENCES chat_spaces(conversation_id) ON DELETE CASCADE, PRIMARY KEY(collection_id,chat_id))",
        "CREATE TABLE collection_members(collection_id BIGINT NOT NULL REFERENCES collections(id) ON DELETE CASCADE, uid BIGINT NOT NULL REFERENCES users(id), PRIMARY KEY(collection_id,uid))"
    }});
    steps.append({23, "Premium avatar frames", {
        "ALTER TABLE users ADD COLUMN avatar_frame TEXT NOT NULL DEFAULT ''",
        "ALTER TABLE users ADD COLUMN avatar_custom TEXT NOT NULL DEFAULT ''"
    }});
    steps.append({24, "Owned multi-groups and unique public IDs", {
        "ALTER TABLE collections ADD COLUMN handle TEXT NOT NULL DEFAULT ''",
        "CREATE UNIQUE INDEX idx_collection_handle ON collections(handle) WHERE handle<>''",
        "ALTER TABLE chat_spaces ADD COLUMN parent_group BIGINT REFERENCES collections(id) ON DELETE SET NULL",
        "CREATE INDEX idx_space_parent ON chat_spaces(parent_group)",
        // Preserve account login names and room membership. Owners can choose a new
        // handle for a legacy room that previously shared its name with a user.
        "UPDATE chat_spaces SET handle='' WHERE handle<>'' AND EXISTS(SELECT 1 FROM users WHERE lower(username)=lower(chat_spaces.handle))"
    }});
    steps.append({25, "Member awards, levels, activity and notice order", {
        "ALTER TABLE notices ADD COLUMN badge_user BIGINT NOT NULL DEFAULT 0",
        "ALTER TABLE notices ADD COLUMN position BIGINT NOT NULL DEFAULT 0",
        "CREATE INDEX notice_order ON notices(badge_user,position,updated_ms)",
        "ALTER TABLE users ADD COLUMN last_use BIGINT NOT NULL DEFAULT 0",
        "ALTER TABLE users ADD COLUMN focus_seconds BIGINT NOT NULL DEFAULT 0",
        "ALTER TABLE users ADD COLUMN prior_bytes BIGINT NOT NULL DEFAULT 0",
        // Older versions only tracked chat focus, not authenticated use.
        QString("UPDATE users SET last_use=%1").arg(QDateTime::currentMSecsSinceEpoch()),
        "ALTER TABLE plan_price ADD COLUMN xp_hour INTEGER NOT NULL DEFAULT 20",
        "ALTER TABLE plan_price ADD COLUMN xp_gb INTEGER NOT NULL DEFAULT 10",
        "ALTER TABLE plan_price ADD COLUMN xp_coin INTEGER NOT NULL DEFAULT 5",
        "CREATE TABLE collection_tabs(collection_id BIGINT NOT NULL REFERENCES collections(id) ON DELETE CASCADE, uid BIGINT NOT NULL REFERENCES users(id) ON DELETE CASCADE, PRIMARY KEY(collection_id,uid))"
    }});
    return steps;
}

QString dialect(QString sql, bool postgres)
{
    if (postgres)
        sql.replace("INTEGER PRIMARY KEY AUTOINCREMENT", "BIGSERIAL PRIMARY KEY")
           .replace(" COLLATE NOCASE", "").replace("BLOB", "BYTEA").replace("INTEGER", "BIGINT");
    return sql;
}
} // namespace

bool StorageManager::migrate()
{
    const bool pg=m_database.postgres;
    const auto steps=migrations(pg);
    const int latest=steps.size();
    auto db=QSqlDatabase::database(m_connectionName,false);
    QSqlQuery q(db);
    bool locked=false;
    QString backup;
    const auto fail=[&](const QString &reason) {
        const auto error=q.lastError();
        q.finish();
        if (locked) QSqlQuery(db).exec("ROLLBACK");
        m_schemaStatus=reason;
        qCCritical(lcStorage) << reason << error.text();
        return false;
    };
    for (int i=0;i<latest;++i)
        if (steps[i].version!=i+1 || steps[i].sql.isEmpty())
            return fail(tr("Invalid migration sequence at step %1.").arg(i+1));

    // VACUUM INTO includes committed WAL data. It cannot run inside a transaction.
    // Recheck the version under the write lock before applying any DDL.
    int observed=0;
    if (!pg) {
        if (!q.exec("PRAGMA user_version") || !q.next()) return fail(tr("Cannot read the SQLite schema version."));
        observed=q.value(0).toInt();
        q.finish();
        if (observed>0 && observed<latest && QFileInfo(m_databasePath).isFile()) {
            const QString dir=QFileInfo(m_databasePath).absolutePath()+"/backups";
            backup=dir+"/"+QFileInfo(m_databasePath).fileName()+QString(".v%1-").arg(observed)
                +QDateTime::currentDateTimeUtc().toString("yyyyMMdd-hhmmss-zzz")+"-"+QUuid::createUuid().toString(QUuid::Id128).left(8)+".sqlite";
            if (!QDir().mkpath(dir) || !q.prepare("VACUUM INTO ?"))
                return fail(tr("Cannot prepare the pre-upgrade backup in %1.").arg(dir));
            q.addBindValue(backup);
            if (!q.exec()) return fail(tr("SQLite backup failed. Check free space and permissions in %1.").arg(dir));
            q.finish();
            qCInfo(lcStorage) << "Pre-upgrade SQLite backup" << backup;
        }
    }
    if (!q.exec(pg ? "BEGIN" : "BEGIN IMMEDIATE")) return fail(tr("Database is busy. Retry after the other server stops."));
    locked=true;
    if (pg && (!q.exec("SET LOCAL lock_timeout='10s'") ||
               !q.exec("SELECT pg_advisory_xact_lock(193700, 417)") ||
               !q.exec("CREATE SCHEMA IF NOT EXISTS qtmeet") ||
               !q.exec("CREATE TABLE IF NOT EXISTS qtmeet.schema_version (version INTEGER PRIMARY KEY)")))
        return fail(tr("Could not lock or initialize the PostgreSQL qtmeet schema."));
    if (!q.exec(pg ? "SELECT coalesce(max(version),0) FROM qtmeet.schema_version" : "PRAGMA user_version") || !q.next())
        return fail(tr("Cannot read the database schema version."));
    const int version=q.value(0).toInt();
    q.finish();
    if (version<0 || version>latest)
        return fail(tr("Database schema %1 is incompatible. This build supports up to %2. Use a matching or newer server.").arg(version).arg(latest));
    if (!pg && version!=observed && version!=latest)
        return fail(tr("The database changed during backup. Retry the upgrade."));
    if (version==0) {
        if (!q.exec(pg ? "SELECT 1 FROM information_schema.tables WHERE table_schema='qtmeet' AND table_name<>'schema_version' LIMIT 1"
                       : "SELECT 1 FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' LIMIT 1") || q.next())
            return fail(tr("This nonempty database has no QtMeet version. Restore its versioned backup or choose an empty database."));
        q.finish();
    }
    if (version<latest && !q.exec("CREATE TABLE IF NOT EXISTS schema_migrations (version INTEGER PRIMARY KEY, name TEXT NOT NULL, applied_ms BIGINT NOT NULL)"))
        return fail(tr("Cannot create the migration history."));
    for (const auto &step:steps) {
        if (step.version<=version) continue;
        const auto failure=tr("Migration %1 (%2) failed. Rolled back to schema %3. See the server log.")
                               .arg(step.version).arg(step.name).arg(version);
        for (const auto &sql:step.sql)
            if (!q.exec(dialect(sql,pg))) return fail(failure);
        if (!q.prepare("INSERT INTO schema_migrations(version,name,applied_ms) VALUES (?,?,?)")) return fail(failure);
        q.addBindValue(step.version);
        q.addBindValue(step.name);
        q.addBindValue(QDateTime::currentMSecsSinceEpoch());
        if (!q.exec() || !q.exec(pg ? QString("INSERT INTO qtmeet.schema_version(version) VALUES (%1)").arg(step.version)
                                    : QString("PRAGMA user_version=%1").arg(step.version)))
            return fail(failure);
    }
    if (!q.exec("SELECT max(version) FROM schema_migrations") || !q.next() || q.value(0).toInt()!=latest)
        return fail(tr("The migration history does not match the schema. Restore a consistent backup."));
    q.finish();
    if (!q.exec("COMMIT")) return fail(tr("Cannot commit the database upgrade."));
    m_schemaStatus=version==latest ? tr("Schema %1 is current.").arg(latest)
        : !version ? tr("Created schema %1.").arg(latest) : tr("Migrated schema %1 to %2.").arg(version).arg(latest);
    if (!backup.isEmpty()) m_schemaStatus+=tr(" Backup in %1.").arg(QFileInfo(backup).absolutePath());
    qCInfo(lcStorage) << m_schemaStatus;
    return true;
}

void StorageManager::closeDatabase()
{
    {
        QSqlDatabase db = QSqlDatabase::database(m_connectionName, false);
        if (db.isOpen())
            db.close();
    }
    QSqlDatabase::removeDatabase(m_connectionName);
}

} // namespace qm
