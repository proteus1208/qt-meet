#include "ChatSpaces.h"
#include "ChatSearch.h"
#include "StorageTypes.h"
#include "common/Logger.h"
#include <QDateTime>
#include <QBuffer>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>
#include <QRegularExpression>

namespace qm {
QString profilePicture(const std::string &data,bool emoji)
{
    QString picture = QStringLiteral("");
    if (!data.empty()) {
        if (data.size()>65536) return {};
        QBuffer bytes;
        bytes.setData(QByteArray::fromStdString(data));
        bytes.open(QIODevice::ReadOnly);
        QImageReader reader(&bytes,"PNG");
        reader.setAutoDetectImageFormat(false);
        if (reader.size()!=QSize(80,80)) return {};
        const auto image=reader.read();
        if (image.isNull()) return {};
        QImage circle(80,80,QImage::Format_ARGB32_Premultiplied);
        circle.fill(Qt::transparent);
        QPainter p(&circle);
        p.setRenderHint(QPainter::Antialiasing);
        QPainterPath mask;
        mask.addEllipse(QRectF(0,0,80,80));
        if (!emoji) p.setClipPath(mask);
        p.drawImage(0,0,image);
        p.end();
        QBuffer out;
        out.open(QIODevice::WriteOnly);
        if (!circle.save(&out,"PNG")) return {};
        picture = "data:image/png;base64," + QString::fromLatin1(out.data().toBase64());
    }
    return picture;
}
// Registrations, room profiles and multi-groups all run on the storage
// thread. Repeat the lookup at write time, even after a successful preview.
QString identityError(QSqlDatabase db,const QString &handle,const QString &title,qint64 chat,qint64 multiGroup)
{
    // Stations paired before the station- prefix have bare UUIDs.
    static const QRegularExpression legacyStation("^[a-fA-F0-9]{8}-(?:[a-fA-F0-9]{4}-){3}[a-fA-F0-9]{12}$");
    if (handle.startsWith("live-",Qt::CaseInsensitive) || handle.startsWith("station-",Qt::CaseInsensitive)
        || legacyStation.match(handle).hasMatch()
        || handle.contains('@')) return QObject::tr("This ID is reserved.");
    QSqlQuery q(db);
    if (!handle.isEmpty()) {
        q.prepare("SELECT 1 FROM users WHERE lower(username)=lower(?) UNION ALL "
                  "SELECT 1 FROM chat_spaces WHERE lower(handle)=lower(?) AND conversation_id<>? UNION ALL "
                  "SELECT 1 FROM collections WHERE lower(handle)=lower(?) AND id<>? LIMIT 1");
        for (const auto &v:QVariantList{handle,handle,chat,handle,multiGroup}) q.addBindValue(v);
        if (!q.exec()) return QObject::tr("Cannot check this ID.");
        if (q.next()) return QObject::tr("This ID is already taken.");
        q.finish();
    }
    if (!title.isEmpty()) {
        q.prepare("SELECT 1 FROM chat_spaces WHERE lower(title)=lower(?) AND conversation_id<>? UNION ALL "
                  "SELECT 1 FROM collections WHERE lower(title)=lower(?) AND id<>? LIMIT 1");
        for (const auto &v:QVariantList{title,chat,title,multiGroup}) q.addBindValue(v);
        if (!q.exec()) return QObject::tr("Cannot check this name.");
        if (q.next()) return QObject::tr("This name is already in use.");
    }
    return {};
}
namespace {
using Request = proto::SpaceRequest;
using Kind = ConversationRecord::Kind;

bool run(QSqlQuery &q, const QString &sql, const QVariantList &args)
{
    q.finish();
    if (!q.prepare(sql)) return false;
    for (const auto &arg : args) q.addBindValue(arg);
    if (q.exec()) return true;
    qCWarning(lcStorage) << "Chat space query failed" << q.lastError().text();
    return false;
}

bool roster(QSqlDatabase db, proto::ChatSpace &space, bool applicants)
{
    QSqlQuery q(db);
    const QString sql = applicants
        ? "SELECT u.id,u.display_name,u.username,0,u.service FROM chat_applications a JOIN users u ON u.id=a.user_id "
          "WHERE a.conversation_id=? ORDER BY a.applied_ms,u.id"
        : "SELECT u.id,u.display_name,u.username,CASE WHEN w.user_id IS NULL THEN 0 ELSE 1 END,u.service "
          "FROM conversation_members m JOIN users u ON u.id=m.user_id "
          "LEFT JOIN chat_writers w ON w.conversation_id=m.conversation_id AND w.user_id=m.user_id "
          "WHERE m.conversation_id=? ORDER BY u.display_name,u.id";
    if (!run(q,sql,{qint64(space.id())})) return false;
    while (q.next()) {
        auto *p = applicants ? space.add_applicants() : space.add_members();
        p->set_id(q.value(0).toULongLong());
        p->set_name(q.value(1).toString().toStdString());
        p->set_username(q.value(2).toString().toStdString());
        p->set_bot(q.value(4).toString()=="bot");
        p->set_writer(q.value(3).toBool() || p->id() == space.owner());
    }
    return true;
}

bool directory(QSqlDatabase db, qint64 me, bool admin, proto::SpaceList &out)
{
    QSqlQuery q(db);
    // Only join message content for accepted members. Administrator access
    // to the directory alone never exposes chat history or attachments.
    if (!run(q,R"(
        SELECT s.conversation_id,s.title,c.kind,s.owner_id,u.display_name,s.archived,
               m.user_id,a.user_id,w.user_id,
               (SELECT count(*) FROM conversation_members WHERE conversation_id=s.conversation_id),
               CASE WHEN lastmsg.deleted=1 THEN 'Message deleted'
                    WHEN lower(f.mime) LIKE 'image/%' THEN '🖼️ Image'
                    WHEN lower(f.mime) LIKE 'video/%' THEN '🎬 Video'
                    ELSE substr(coalesce(nullif(lastmsg.text,''),f.name),1,160) END,lastmsg.timestamp_ms,
               u.service,s.departing,
               (SELECT count(*) FROM messages x WHERE x.conversation_id=m.conversation_id
                AND (x.recipient=0 OR x.recipient=m.user_id) AND x.from_user<>m.user_id AND x.deleted=0 AND x.id>coalesce((SELECT last_seen FROM chat_reads
                   WHERE user_id=m.user_id AND conversation_id=m.conversation_id),0)),s.picture,s.handle,s.hidden,i.user_id,s.parent_group
          FROM chat_spaces s JOIN conversations c ON c.id=s.conversation_id
          JOIN users u ON u.id=s.owner_id
          LEFT JOIN conversation_members m ON m.conversation_id=s.conversation_id AND m.user_id=?
          LEFT JOIN chat_invites i ON i.conversation_id=s.conversation_id AND i.user_id=?
          LEFT JOIN chat_applications a ON a.conversation_id=s.conversation_id AND a.user_id=?
          LEFT JOIN chat_writers w ON w.conversation_id=s.conversation_id AND w.user_id=?
          LEFT JOIN messages lastmsg ON lastmsg.id=(SELECT max(id) FROM messages WHERE conversation_id=m.conversation_id AND (recipient=0 OR recipient=m.user_id))
          LEFT JOIN files f ON f.file_id=lastmsg.file_id
         WHERE (s.archived=0 AND (s.hidden=0 OR m.user_id IS NOT NULL OR i.user_id IS NOT NULL)) OR ?=1 ORDER BY lower(s.title),s.conversation_id)",
         {me,me,me,me,int(admin)})) return false;
    while (q.next()) {
        auto *s = out.add_spaces();
        s->set_id(q.value(0).toULongLong());
        s->set_title(q.value(1).toString().toStdString());
        s->set_channel(q.value(2).toInt() == int(Kind::Channel));
        s->set_owner(q.value(3).toULongLong());
        s->set_owner_name(q.value(4).toString().toStdString());
        s->set_archived(q.value(5).toBool());
        s->set_member(!q.value(6).isNull());
        s->set_pending(!q.value(7).isNull());
        s->set_writable(s->member() && (!s->channel() || qint64(s->owner()) == me || !q.value(8).isNull()));
        s->set_count(q.value(9).toUInt());
        s->set_preview(q.value(10).toString().toStdString());
        s->set_last_ms(q.value(11).toLongLong());
        s->set_news(q.value(12).toString()=="news");
        s->set_departing(q.value(13).toBool());
        s->set_unread(q.value(14).toUInt());
        s->set_picture(q.value(15).toString().toStdString());
        s->set_handle(q.value(16).toString().toStdString());
        s->set_private_space(q.value(17).toBool());
        s->set_invited(!q.value(18).isNull());
        s->set_parent_group(q.value(19).toULongLong());
        if (s->news() && s->count()) s->set_count(s->count()-1);
        if (!s->news() && (admin || qint64(s->owner()) == me)
                && (!roster(db,*s,false) || !roster(db,*s,true))) return false;
    }
    return true;
}

QString update(QSqlDatabase db, qint64 me, const Request &r, bool admin, proto::SpaceList &out)
{
    const auto action = r.action();
    const auto title = QString::fromStdString(r.title()).simplified();
    const auto now = QDateTime::currentMSecsSinceEpoch();
    const QString denied = QObject::tr("You cannot perform this action.");
    const QString failed = QObject::tr("Could not save changes. Refresh and try again.");
    const QString stale = QObject::tr("This request or membership has changed. Refresh the list.");
    if ((action == Request::CREATE || action == Request::RENAME || action == Request::PROFILE) && (title.isEmpty() || title.size() > 80))
        return QObject::tr("Enter a name of 1–80 characters.");
    QSqlQuery q(db);
    QString handle=QString::fromStdString(r.handle()).trimmed().toLower();
    if (handle.startsWith('@')) handle.remove(0,1);
    if (handle.isEmpty()) handle=QStringLiteral("");
    if (action==Request::CREATE || action==Request::PROFILE || action==Request::CHECK_ID || action==Request::RENAME) {
        static const QRegularExpression valid("^[a-z][a-z0-9_]{2,31}$");
        if (!handle.isEmpty() && !valid.match(handle).hasMatch()) return QObject::tr("Use 3–32 letters, numbers or underscores, starting with a letter.");
        const auto id=action==Request::CREATE ? 0LL : qint64(r.id());
        const bool multi=action==Request::CHECK_ID && r.check_multi_group();
        const auto error=identityError(db,handle,title,multi ? 0 : id,multi ? id : 0);
        if (!error.isEmpty() || action==Request::CHECK_ID) return error;
    }
    if (action == Request::CREATE) {
        if (admin || me <= 0) return denied;
        if (!run(q,"SELECT can_group,can_channel FROM users WHERE id=? AND service='' AND approved=1 "
                   "AND restricted_until>=0 AND restricted_until<=?",{me,now}) || !q.next()) return denied;
        if (!q.value(r.channel() ? 1 : 0).toBool())
            return r.channel() ? QObject::tr("Your role cannot create channels.")
                               : QObject::tr("Your role cannot create groups.");
        q.finish();
        const auto parent=qint64(r.parent_group());
        if (parent && (!run(q,"SELECT 1 FROM collections WHERE id=? AND owner_id=?",{parent,me}) || !q.next())) return denied;
        if (r.invitees_size()>50 || (parent && r.invitees_size())) return denied;
        if (!run(q,"INSERT INTO conversations(kind,created_ms) VALUES(?,?) RETURNING id",
                 {int(r.channel() ? Kind::Channel : Kind::Group),now}) || !q.next()) return failed;
        const qint64 id = q.value(0).toLongLong();
        if (!run(q,"INSERT INTO chat_spaces(conversation_id,title,owner_id,handle,hidden) VALUES(?,?,?,?,?)",{id,title,me,handle,int(r.private_space())})
            || !run(q,"INSERT INTO conversation_members(conversation_id,user_id) VALUES(?,?)",{id,me})) return failed;
        if (parent) {
            if (!run(q,"UPDATE chat_spaces SET parent_group=?,hidden=1 WHERE conversation_id=?",{parent,id})
                || !run(q,"INSERT INTO collection_chats VALUES(?,?)",{parent,id})
                || !run(q,"INSERT INTO conversation_members(conversation_id,user_id) SELECT ?,uid FROM collection_members WHERE collection_id=? ON CONFLICT DO NOTHING",{id,parent})) return failed;
        }
        for (const auto &name:r.invitees()) {
            Request invite;
            invite.set_action(Request::INVITE);
            invite.set_id(id);
            invite.set_invite_username(name);
            const auto problem=update(db,me,invite,false,out);
            if (!problem.isEmpty()) return problem;
        }
        out.set_created(id);
        return {};
    }
    const qint64 id = r.id();
    if (!run(q,"SELECT s.owner_id,c.kind,s.archived,s.departing,u.service,s.hidden,s.parent_group FROM chat_spaces s JOIN conversations c ON c.id=s.conversation_id "
               "JOIN users u ON u.id=s.owner_id "
               "WHERE s.conversation_id=?",{id}) || !q.next()) return stale;
    const qint64 owner = q.value(0).toLongLong();
    const bool channel = q.value(1).toInt() == int(Kind::Channel);
    const bool archived = q.value(2).toBool();
    const bool departing = q.value(3).toBool();
    const bool hidden=q.value(5).toBool();
    const bool child=!q.value(6).isNull();
    if (child && (action==Request::INVITE || action==Request::LEAVE || action==Request::REMOVE ||
                  action==Request::STEP_DOWN || action==Request::TRANSFER || action==Request::APPLY))
        return QObject::tr("Manage membership in the parent multi-group.");
    const bool newsPhoto = admin && action==Request::PHOTO && q.value(4).toString()=="news";
    if (q.value(4).toString()=="news" && !newsPhoto) return denied;
    if (admin && action == Request::DELETE_SPACE) {
        q.finish();
        if (!archiveMessages(db,id,0,0)) return failed;
        // Remove conversation data and attachment references in this transaction.
        // Shared content can still be referenced by another upload or chat.
        if (!run(q,"DELETE FROM reactions WHERE message_id IN (SELECT id FROM messages WHERE conversation_id=?)",{id})
            || !run(q,"DELETE FROM chat_reads WHERE conversation_id=?",{id})
            || !run(q,"INSERT INTO blob_cleanup(sha256,due_ms) SELECT DISTINCT f.sha256,0 FROM files f JOIN messages m "
                       "ON m.file_id=f.file_id WHERE m.conversation_id=? ON CONFLICT(sha256) DO NOTHING",{id})
            || !run(q,"DELETE FROM files WHERE file_id IN (SELECT file_id FROM messages WHERE conversation_id=?) "
                       "AND NOT EXISTS (SELECT 1 FROM messages m WHERE m.file_id=files.file_id AND m.conversation_id<>?)",{id,id})
            || !run(q,"DELETE FROM conversations WHERE id=?",{id})) return failed;
        return {};
    }
    if (admin) {
        if (!newsPhoto && action != Request::RENAME && action != Request::TRANSFER && action != Request::ARCHIVE
            && action != Request::RESTORE && action != Request::REMOVE) return denied;
    } else if (archived || (me != owner && action != Request::APPLY && action != Request::CANCEL
                            && action != Request::LEAVE && action!=Request::ACCEPT_INVITE && action!=Request::DECLINE_INVITE)) return denied;
    if (action==Request::PROFILE) {
        if (!run(q,"UPDATE chat_spaces SET title=?,handle=?,hidden=? WHERE conversation_id=?",
                 {title,handle,int(child || r.private_space()),id})) return failed;
        if (r.private_space() && !hidden && !run(q,"DELETE FROM chat_applications WHERE conversation_id=?",{id})) return failed;
        return {};
    }
    if (action==Request::INVITE) {
        auto username=QString::fromStdString(r.invite_username()).trimmed();
        if (username.startsWith('@')) username.remove(0,1);
        if (!run(q,"SELECT id FROM users WHERE lower(username)=lower(?) AND service='' AND approved=1 "
                   "AND id NOT IN (SELECT user_id FROM conversation_members WHERE conversation_id=?) "
                   "AND id NOT IN (SELECT user_id FROM blocked_peers WHERE peer=?)",{username,id,me}) || !q.next())
            return QObject::tr("Account unavailable or already a member.");
        const auto invitee=q.value(0);
        if (!run(q,"INSERT INTO chat_invites(conversation_id,user_id) VALUES(?,?) ON CONFLICT DO NOTHING",{id,invitee})) return failed;
        if (!q.numRowsAffected()) return QObject::tr("This person already has an invitation.");
        return run(q,"DELETE FROM chat_applications WHERE conversation_id=? AND user_id=?",{id,invitee}) ? QString{} : failed;
    }
    if (action==Request::ACCEPT_INVITE || action==Request::DECLINE_INVITE) {
        if (!run(q,"DELETE FROM chat_invites WHERE conversation_id=? AND user_id=?",{id,me}) || q.numRowsAffected()!=1) return denied;
        if (action==Request::ACCEPT_INVITE && !run(q,"INSERT INTO conversation_members(conversation_id,user_id) VALUES(?,?)",{id,me})) return failed;
        return {};
    }
    const qint64 target = action == Request::LEAVE || action == Request::CANCEL ? me : qint64(r.target());
    if (action == Request::PHOTO) {
        const auto picture=profilePicture(r.photo());
        if (picture.isNull()) return failed;
        return run(q,"UPDATE chat_spaces SET picture=? WHERE conversation_id=?",{picture,id}) ? QString{} : failed;
    }
    if (action == Request::STEP_DOWN || action == Request::STAY)
        return run(q,"UPDATE chat_spaces SET departing=? WHERE conversation_id=?",
                   {int(action == Request::STEP_DOWN),id}) ? QString{} : failed;
    if (action == Request::RENAME)
        return run(q,"UPDATE chat_spaces SET title=? WHERE conversation_id=?",{title,id}) ? QString{} : failed;
    if (action == Request::ARCHIVE || action == Request::RESTORE) {
        if (!admin) return denied;
        return run(q,"UPDATE chat_spaces SET archived=? WHERE conversation_id=?",
                   {int(action == Request::ARCHIVE),id}) ? QString{} : failed;
    }
    if (action == Request::APPLY) {
        if (hidden || !run(q,"SELECT 1 FROM chat_invites WHERE conversation_id=? AND user_id=?",{id,me}) || q.next()) return denied;
        if (!run(q,"SELECT 1 FROM conversation_members WHERE conversation_id=? AND user_id=?",{id,me})) return failed;
        if (q.next()) return stale;
        return run(q,"INSERT INTO chat_applications(conversation_id,user_id,applied_ms) VALUES(?,?,?) "
                     "ON CONFLICT DO NOTHING",{id,me,now}) ? QString{} : failed;
    }
    if (target <= 0 || target == owner) return denied;
    if (action == Request::CANCEL || action == Request::APPROVE || action == Request::REJECT) {
        if (!run(q,"DELETE FROM chat_applications WHERE conversation_id=? AND user_id=?",{id,target})
            || q.numRowsAffected() != 1) return stale;
        if (action == Request::APPROVE &&
            !run(q,"INSERT INTO conversation_members(conversation_id,user_id) VALUES(?,?)",{id,target})) return failed;
        return {};
    }
    if (!run(q,"SELECT 1 FROM conversation_members WHERE conversation_id=? AND user_id=?",{id,target})
        || !q.next()) return stale;
    switch (action) {
    case Request::TRANSFER:
        if (!run(q,"SELECT 1 FROM users WHERE id=? AND service='' AND approved=1 "
                   "AND restricted_until>=0 AND restricted_until<=?",{target,now}) || !q.next())
            return QObject::tr("Choose an unrestricted member as the new owner.");
        if (!run(q,"UPDATE chat_spaces SET owner_id=?,departing=0 WHERE conversation_id=?",{target,id})
            || !run(q,"DELETE FROM chat_writers WHERE conversation_id=? AND user_id IN (?,?)",{id,target,owner}))
            return failed;
        if (departing && (!run(q,"DELETE FROM conversation_members WHERE conversation_id=? AND user_id=?",{id,owner})
                        || !run(q,"DELETE FROM chat_reads WHERE conversation_id=? AND user_id=?",{id,owner}))) return failed;
        return {};
    case Request::GRANT:
    case Request::REVOKE:
        if (!channel || me != owner) return denied;
        return run(q,action == Request::GRANT
                    ? "INSERT INTO chat_writers(conversation_id,user_id) VALUES(?,?) ON CONFLICT DO NOTHING"
                    : "DELETE FROM chat_writers WHERE conversation_id=? AND user_id=?",{id,target}) ? QString{} : failed;
    case Request::LEAVE:
    case Request::REMOVE:
        if (!run(q,"DELETE FROM chat_writers WHERE conversation_id=? AND user_id=?",{id,target})
            || !run(q,"DELETE FROM chat_reads WHERE conversation_id=? AND user_id=?",{id,target})
            || !run(q,"DELETE FROM conversation_members WHERE conversation_id=? AND user_id=?",{id,target}))
            return failed;
        return {};
    default: return denied;
    }
}
} // namespace

proto::SpaceList manageChatSpaces(QSqlDatabase db, UserId user, const Request &req, bool admin)
{
    proto::SpaceList out;
    auto fail = [&](const QString &reason) {
        out.Clear();
        out.set_error(reason.toStdString());
        return out;
    };
    if (admin == bool(user)) return fail(QObject::tr("Invalid account."));
    if (req.action()==Request::CHECK_ID) {
        if (req.ByteSizeLong()>512) return fail(QObject::tr("Name or ID too long."));
        const auto error=update(db,qint64(user),req,admin,out);
        if (!error.isEmpty()) return fail(error);
        return out;
    }
    if (req.action() != Request::LIST) {
        if (!db.transaction()) return fail(QObject::tr("Could not start transaction."));
        const auto error = update(db,qint64(user),req,admin,out);
        if (!error.isEmpty() || !db.commit()) {
            db.rollback();
            return fail(error.isEmpty() ? QObject::tr("Could not commit changes.") : error);
        }
    }
    if (!directory(db,qint64(user),admin,out)) return fail(QObject::tr("Could not load groups and channels."));
    return out;
}

bool chatAccess(QSqlDatabase db, ConversationId id, UserId user, bool writing, QString *spaceTitle, bool reacting)
{
    QSqlQuery q(db);
    if (!run(q,"SELECT c.kind,s.title,s.owner_id,s.archived,w.user_id FROM conversation_members m "
               "JOIN users actor ON actor.id=m.user_id JOIN conversations c ON c.id=m.conversation_id "
               "LEFT JOIN chat_spaces s ON s.conversation_id=c.id "
               "LEFT JOIN chat_writers w ON w.conversation_id=c.id AND w.user_id=m.user_id "
               "WHERE m.conversation_id=? AND m.user_id=? AND actor.restricted_until>=0 AND actor.restricted_until<=?",
             {qint64(id),qint64(user),QDateTime::currentMSecsSinceEpoch()}) || !q.next()) return false;
    const auto kind = Kind(q.value(0).toInt());
    if (kind==Kind::Direct && writing) {
        return run(q,"SELECT 1 FROM conversation_members p JOIN users u ON u.id=p.user_id "
                     "WHERE p.conversation_id=? AND (u.service='removed' OR EXISTS (SELECT 1 FROM blocked_peers b "
                     "WHERE (b.user_id=? AND b.peer=p.user_id) OR (b.peer=? AND b.user_id=p.user_id)))",
                   {qint64(id),qint64(user),qint64(user)}) && !q.next();
    }
    if (kind==Kind::Meeting && writing) {
        return run(q,"SELECT 1 FROM meetings WHERE conversation_id=? AND active=0",{qint64(id)}) && !q.next();
    }
    if (kind == Kind::Direct || kind == Kind::Meeting) return true;
    if (q.value(1).isNull() || q.value(3).toBool()) return false;
    if (spaceTitle) *spaceTitle = q.value(1).toString();
    return !writing || (reacting && kind==Kind::Channel) || kind == Kind::Group || q.value(2).toULongLong() == user || !q.value(4).isNull();
}
} // namespace qm
