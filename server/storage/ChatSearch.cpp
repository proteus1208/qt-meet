#include "ChatSearch.h"
#include "StorageTypes.h"
#include "common/Logger.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QDateTime>
#include <QUrl>
#include <limits>

namespace qm {
namespace {
constexpr int pageSize=40;
using Kind=ConversationRecord::Kind;

bool run(QSqlQuery &q,const QString &sql,const QVariantList &bindings={})
{
    q.setForwardOnly(true);
    if (q.prepare(sql)) {
        for (const auto &value : bindings) q.addBindValue(value);
        if (q.exec()) return true;
    }
    qCWarning(lcStorage) << "Chat search failed" << q.lastError().text();
    return false;
}

QString kindName(int type)
{
    switch (Kind(type)) {
    case Kind::Direct: return "personal";
    case Kind::Group: return "group";
    case Kind::Channel: return "channel";
    case Kind::Meeting: return "meeting";
    }
    return "chat";
}

QString snippet(const QString &value,int offset)
{
    int start=qMax(0,offset-50);
    if (start && value.at(start).isLowSurrogate()) --start;
    auto result=value.mid(start,220);
    if (!result.isEmpty() && result.back().isHighSurrogate()) result.chop(1);
    return (start ? QStringLiteral("…") : QString())+result+
           (start+result.size()<value.size() ? QStringLiteral("…") : QString());
}

// Use bound literal substrings. SQLite's built-in lower() folds ASCII only,
// so non-ASCII requests use Qt's Unicode matching on the streamed rows.
QString prefilter(const QString &query,const QStringList &columns,QVariantList &bindings)
{
    if (query.isEmpty()) return {};
    for (auto c : query) if (c.unicode()>127) return {};
    QString escaped=query.toLower();
    escaped.replace("!","!!").replace("%","!%").replace("_","!_");
    QStringList terms;
    for (const auto &column : columns) {
        terms.append("lower("+column+") LIKE ? ESCAPE '!'");
        bindings.append("%"+escaped+"%");
    }
    return " AND ("+terms.join(" OR ")+")";
}
} // namespace

bool archiveMessages(QSqlDatabase db,ConversationId room,MessageId message,UserId author)
{
    // The caller performs the destructive change in the same transaction.
    // Only whole-space removal may copy more than one message.
    if (!room || bool(message)!=bool(author)) return false;
    QSqlQuery q(db);
    QString sql=R"(INSERT INTO audit_deleted(message_id,conversation_id,author_id,body,attachment,sent_ms,deleted_ms)
        SELECT m.id,m.conversation_id,m.from_user,m.text,f.name,m.timestamp_ms,?
        FROM messages m LEFT JOIN files f ON f.file_id=m.file_id WHERE m.conversation_id=?)";
    QVariantList args{QDateTime::currentMSecsSinceEpoch(),qint64(room)};
    if (message) {
        sql+=" AND m.id=? AND m.from_user=? AND m.deleted=0";
        args << qint64(message) << qint64(author);
    } else {
        QSqlQuery saveRoom(db);
        if (!run(saveRoom,"INSERT INTO audit_rooms(conversation_id,kind,title) SELECT c.id,c.kind,s.title "
                          "FROM conversations c JOIN chat_spaces s ON s.conversation_id=c.id WHERE c.id=?",
                 {qint64(room)})) return false;
    }
    sql+=" ON CONFLICT(message_id) DO NOTHING";
    return run(q,sql,args) && (!message || q.numRowsAffected()==1);
}

std::optional<proto::ChatSearchRes> searchVisible(QSqlDatabase db,UserId viewer,const proto::ChatSearchReq &r)
{
    const QString term=QString::fromStdString(r.query()).trimmed();
    if (!viewer || term.size()>128 || (term.isEmpty() && !r.mine())) return {};
    QString sql=R"(SELECT m.id,m.conversation_id,c.kind,m.text,f.name,m.timestamp_ms,u.display_name,
                    p.user_id,coalesce(s.title,other.display_name,mt.title)
        FROM messages m
        JOIN conversation_members own ON own.conversation_id=m.conversation_id AND own.user_id=?
        JOIN conversations c ON c.id=m.conversation_id
        JOIN users u ON u.id=m.from_user
        LEFT JOIN conversation_members p ON p.conversation_id=c.id AND c.kind=0 AND p.user_id<>own.user_id
        LEFT JOIN users other ON other.id=p.user_id
        LEFT JOIN chat_spaces s ON s.conversation_id=c.id
        LEFT JOIN meetings mt ON mt.conversation_id=c.id
        LEFT JOIN cleared_chats h ON h.user_id=own.user_id AND h.conversation_id=c.id
        LEFT JOIN files f ON f.file_id=m.file_id
        WHERE c.kind<>1 AND (m.recipient=0 OR m.recipient=own.user_id) AND m.deleted=0 AND m.id>coalesce(h.through_id,0) AND coalesce(s.archived,0)=0
        AND m.id<?)";
    QVariantList args{qint64(viewer),r.before_message_id() ? qint64(r.before_message_id()) : std::numeric_limits<qint64>::max()};
    if (r.conversation_id()) {
        sql+=" AND m.conversation_id=?";
        args << qint64(r.conversation_id());
    }
    if (r.mine()) sql+=" AND m.from_user=own.user_id";
    const auto filter=prefilter(term,{"m.text","f.name"},args);
    sql+=filter+" ORDER BY m.id DESC";
    // Let the database stop after the extra row when it can match the whole term.
    // Unicode fallback needs to skip non-matches as rows are streamed.
    if (term.isEmpty() || !filter.isEmpty()) sql+=" LIMIT "+QString::number(pageSize+1);
    QSqlQuery q(db);
    if (!run(q,sql,args)) return {};
    proto::ChatSearchRes out;
    while (q.next()) {
        const auto body=q.value(3).toString(), attachment=q.value(4).toString();
        const auto content=body.isEmpty() ? attachment : attachment.isEmpty() ? body : body+" · "+attachment;
        const int offset=content.indexOf(term,0,Qt::CaseInsensitive);
        if (offset<0 && filter.isEmpty()) continue;
        if (out.hits_size()>=pageSize) {
            out.set_next_before(out.hits(pageSize-1).message_id());
            break;
        }
        auto *hit=out.add_hits();
        hit->set_message_id(q.value(0).toULongLong());
        hit->set_conversation_id(q.value(1).toULongLong());
        hit->set_kind(kindName(q.value(2).toInt()).toStdString());
        hit->set_snippet(snippet(content,offset).toStdString());
        hit->set_timestamp_ms(q.value(5).toLongLong());
        hit->set_author(q.value(6).toString().toStdString());
        hit->set_peer_id(q.value(7).toULongLong());
        hit->set_title(q.value(8).toString().toStdString());
    }
    if (q.lastError().isValid()) return {};
    return out;
}

QVariantMap auditMessages(QSqlDatabase db,ConversationId room,const QString &query,bool removedOnly,MessageId after,int category,qint64 fromMs,qint64 untilMs,bool hideDeleted)
{
    const QVariantMap failed{{"error",QObject::tr("Could not read the audit history.")}};
    QVariantMap page;
    if (!after) {
        QSqlQuery rooms(db);
        if (!run(rooms,R"(
            SELECT c.id,c.kind,coalesce(s.title,mt.title,
              (SELECT u.display_name FROM conversation_members cm JOIN users u ON u.id=cm.user_id
               WHERE cm.conversation_id=c.id ORDER BY cm.user_id LIMIT 1) || ' ↔ ' ||
              (SELECT u.display_name FROM conversation_members cm JOIN users u ON u.id=cm.user_id
               WHERE cm.conversation_id=c.id ORDER BY cm.user_id DESC LIMIT 1)),0,
              (SELECT m.timestamp_ms FROM messages m WHERE m.conversation_id=c.id ORDER BY m.id DESC LIMIT 1),
              CASE WHEN c.direct_key IS NOT NULL THEN (SELECT m.from_user FROM messages m WHERE m.conversation_id=c.id ORDER BY m.id DESC LIMIT 1) ELSE 0 END
            FROM conversations c LEFT JOIN chat_spaces s ON s.conversation_id=c.id
            LEFT JOIN meetings mt ON mt.conversation_id=c.id
            WHERE EXISTS (SELECT 1 FROM messages m WHERE m.conversation_id=c.id)
            UNION ALL SELECT r.conversation_id,r.kind,r.title,1,
              (SELECT d.sent_ms FROM audit_deleted d WHERE d.conversation_id=r.conversation_id ORDER BY d.message_id DESC LIMIT 1),0
            FROM audit_rooms r ORDER BY 5 DESC,1 DESC)")) return failed;
        QVariantList entries;
        while (rooms.next()) {
            entries.append(QVariantMap{{"id",rooms.value(0).toLongLong()},{"kind",kindName(rooms.value(1).toInt())},
                {"title",rooms.value(2).toString()},{"removed",rooms.value(3).toBool()},{"updated",rooms.value(4).toLongLong()},{"peer",rooms.value(5).toLongLong()}});
        }
        page.insert("rooms",entries);
    }
    QString sql=R"(SELECT a.mid,a.cid,a.body,a.attachment,a.sent,a.deleted_at,a.removed,u.display_name,u.username,
        (SELECT count(*) FROM cleared_chats h WHERE h.conversation_id=a.cid AND h.through_id>=a.mid),a.photo,a.author
        FROM (
            SELECT m.id AS mid,m.conversation_id AS cid,m.text AS body,f.name AS attachment,
              m.timestamp_ms AS sent,0 AS deleted_at,m.deleted AS removed,m.from_user AS author,
              CASE WHEN f.mime IN ('image/jpeg','image/png','image/webp','image/gif') THEN f.blob_path END AS photo
            FROM messages m LEFT JOIN files f ON f.file_id=m.file_id
            WHERE NOT EXISTS (SELECT 1 FROM audit_deleted d WHERE d.message_id=m.id)
            UNION ALL
            SELECT message_id,conversation_id,body,attachment,sent_ms,deleted_ms,1,author_id,NULL FROM audit_deleted
        ) a JOIN users u ON u.id=a.author WHERE a.mid>?)";
    QVariantList args{qint64(after)};
    if (room) { sql+=" AND a.cid=?"; args << qint64(room); }
    if (fromMs>0) { sql+=" AND a.sent>=?"; args<<fromMs; }
    if (untilMs>0) { sql+=" AND a.sent<?"; args<<untilMs; }
    if (hideDeleted)
        sql+=" AND a.removed=0 AND NOT EXISTS (SELECT 1 FROM cleared_chats h WHERE h.conversation_id=a.cid AND h.through_id>=a.mid)";
    if (category==5) sql+=" AND coalesce(a.attachment,'')<>''";
    if (category==1 || category==2) {
        sql+=" AND coalesce(a.attachment,'')<>'' AND ";
        if (category==2) sql+="NOT ";
        QStringList formats;
        for (auto ext:{"jpg","jpeg","png","webp","bmp","gif","mp4","m4v","mov","avi","mkv","webm","mp3","ogg","wav","aac","flac","opus","m4a"})
            formats.append("lower(a.attachment) LIKE '%."+QString(ext)+"'");
        sql+="("+formats.join(" OR ")+")";
    }
    if (removedOnly)
        sql+=" AND (a.removed=1 OR EXISTS (SELECT 1 FROM cleared_chats h WHERE h.conversation_id=a.cid AND h.through_id>=a.mid))";
    const auto term=query.trimmed().left(128);
    const auto filter=prefilter(term,{"a.body","a.attachment","u.display_name","u.username"},args);
    sql+=filter+" ORDER BY a.mid ASC";
    if (term.isEmpty() || !filter.isEmpty()) sql+=" LIMIT "+QString::number(pageSize+1);
    QSqlQuery q(db);
    if (!run(q,sql,args)) return failed;
    QVariantList results;
    while (q.next()) {
        if (filter.isEmpty() && !term.isEmpty() && !q.value(2).toString().contains(term,Qt::CaseInsensitive)
            && !q.value(3).toString().contains(term,Qt::CaseInsensitive)
            && !q.value(7).toString().contains(term,Qt::CaseInsensitive)
            && !q.value(8).toString().contains(term,Qt::CaseInsensitive)) continue;
        if (results.size()>=pageSize) {
            page.insert("next",results.last().toMap().value("id"));
            break;
        }
        results.append(QVariantMap{{"id",q.value(0).toLongLong()},{"chat",q.value(1).toLongLong()},
            {"body",q.value(2).toString()},{"attachment",q.value(3).toString()},
            {"sent",q.value(4).toLongLong()},{"deletedAt",q.value(5).toLongLong()},
            {"deleted",q.value(6).toBool()},{"author",q.value(7).toString()},
            {"username",q.value(8).toString()},{"cleared",q.value(9).toInt()},
            {"photo",q.value(10).toString().isEmpty() ? QUrl() : QUrl::fromLocalFile(q.value(10).toString())},
            {"authorId",q.value(11).toLongLong()}});
    }
    if (q.lastError().isValid()) return failed;
    page.insert("results",results);
    return page;
}
} // namespace qm
