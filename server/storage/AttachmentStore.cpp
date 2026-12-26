#include "AttachmentStore.h"
#include "Accounts.h"
#include "ChatSpaces.h"
#include "common/Logger.h"

#include <QFile>
#include <QUrl>
#include <QTimeZone>
#include <utility>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QStorageInfo>
#include <limits>

namespace qm::attachments {
namespace {
using Args=QVariantList;
constexpr qint64 Hour=3600000;
const qint64 processStart=QDateTime::currentMSecsSinceEpoch();
const QRegularExpression digest("^[0-9a-f]{64}$");

QSqlQuery run(QSqlDatabase db,const QString &sql,const Args &args={})
{
    QSqlQuery q(db);
    if (q.prepare(sql)) {
        for (const auto &arg:args) q.addBindValue(arg);
        if (q.exec()) return q;
    }
    qCWarning(lcStorage) << "Attachment query failed" << q.lastError().text();
    throw QStringLiteral("Could not update attachment storage.");
}

qint64 scalar(QSqlDatabase db,const QString &sql,const Args &args={})
{
    auto q=run(db,sql,args);
    if (!q.next()) throw QStringLiteral("Missing storage settings.");
    return q.value(0).toLongLong();
}

struct Notice {
    quint64 room,id;
    QString text;
    QList<quint64> recipients;
};
struct Changes {
    QList<Notice> notices;
    QSet<quint64> owners;
    QSet<QString> hashes;
};

bool safeDirectory(const QString &root,const QString &path)
{
    const QFileInfo parent(root),dir(path);
    return !root.isEmpty() && parent.isDir() && !parent.isSymLink() && !parent.isJunction()
        && dir.isDir() && !dir.isSymLink() && !dir.isJunction()
        && dir.canonicalPath()==parent.canonicalFilePath();
}

struct Folder {
    QString key, path;
    qint64 cap, used;
    bool fits(QSqlDatabase db,qint64 size) const {
        if (cap<0) return true;
        if (size>cap) return false;
        const auto stored=scalar(db,"SELECT coalesce(sum(amount),0) FROM (SELECT max(size) AS amount "
            "FROM files WHERE complete=1 AND folder=? GROUP BY sha256) hashes",{key});
        return size<=cap-stored;
    }
};

QList<Folder> folders(QSqlDatabase db,const QString &root,bool usage=false)
{
    QList<Folder> list;
    auto q=run(db,usage ?
        "SELECT path,quota,coalesce(n.bytes,0) FROM attachment_folders LEFT JOIN "
        "(SELECT folder,sum(amount) AS bytes FROM (SELECT folder,sha256,max(size) AS amount FROM files "
        "WHERE complete=1 GROUP BY folder,sha256) hashes GROUP BY folder) n ON n.folder=path ORDER BY added_ms DESC,path"
        : "SELECT path,quota,0 FROM attachment_folders ORDER BY added_ms DESC,path");
    while (q.next()) {
        const auto key=q.value(0).toString();
        list.append({key,key.isEmpty()?root:key,q.value(1).toLongLong(),q.value(2).toLongLong()});
    }
    return list;
}

bool online(const QString &path)
{
    const QFileInfo f(path);
    return f.isDir() && f.isWritable() && !f.isSymLink() && !f.isJunction();
}

QString blob(const QString &path,const QString &hash)
{
    return path+"/"+hash.left(2)+"/"+hash.mid(2);
}

// The durable queue survives a crash between commit and unlink, or an open
// Windows download handle. Only remove server-generated paths inside blobs.
qint64 unlinkBlob(QSqlDatabase db,const QString &root,const QString &hash)
{
    if (root.isEmpty() || !digest.match(hash).hasMatch()) return 0;
    qint64 bytes=0;
    if (!scalar(db,"SELECT count(*) FROM files WHERE sha256=?",{hash})) {
        bool retry=false;
        for (const auto &folder:folders(db,root)) {
            if (!online(folder.path)) { retry=true; continue; }
            const auto shard=folder.path+"/"+hash.left(2);
            const QFileInfo f(blob(folder.path,hash));
            if (!f.exists()) continue;
            if (!safeDirectory(folder.path,shard) || f.isSymLink() || !f.isFile()) return bytes;
            const auto size=f.size();
            if (!QFile::remove(f.filePath())) return bytes;
            bytes+=size;
        }
        if (retry) return bytes;
    }
    run(db,"DELETE FROM blob_cleanup WHERE sha256=?",{hash});
    return bytes;
}

void enqueue(QSqlDatabase db,const QString &hash,qint64 due)
{
    run(db,"INSERT INTO blob_cleanup(sha256,due_ms) VALUES(?,?) ON CONFLICT(sha256) DO UPDATE SET due_ms=excluded.due_ms",{hash,due});
}

qint64 publish(QSqlDatabase db,const QString &root,StorageManager &store,const Changes &changes)
{
    QSet<quint64> rooms;
    for (const auto &n:changes.notices) {
        rooms.insert(n.room);
        for (auto recipient:n.recipients) Q_EMIT store.attachmentExpired(recipient,n.room,n.id,n.text);
    }
    for (auto room:rooms) Q_EMIT store.messageChanged(room);
    for (auto owner:changes.owners) Q_EMIT store.accountChanged(owner);
    qint64 freed=0;
    for (const auto &hash:changes.hashes) {
        try { freed+=unlinkBlob(db,root,hash); }
        catch (const QString &) { /* retry from the committed queue */ }
    }
    return freed;
}

// Meeting retention can detach just one occurrence of an attachment.
// A quota eviction removes all of this owner's references to the chosen hash.
void expireMessage(QSqlDatabase db,Changes &changes,quint64 room,quint64 id,const QString &name,
                   const QString &caption,const QString &reason,qint64 now)
{
    const auto date=QDateTime::fromMSecsSinceEpoch(now,QTimeZone::UTC).toString("yyyy-MM-dd HH:mm 'UTC'");
    auto text=QStringLiteral("%1 · File removed %2 (%3)").arg(name.left(255),date,reason);
    if (!caption.isEmpty()) text=caption+"\n"+text;
    if (run(db,"UPDATE messages SET file_id=NULL,text=? WHERE id=? AND file_id IS NOT NULL",
            {text,qint64(id)}).numRowsAffected()!=1) throw QStringLiteral("Attachment changed during cleanup.");
    Notice n{room,id,text,{}};
    auto recipients=run(db,"SELECT c.user_id FROM conversation_members c LEFT JOIN cleared_chats h "
                           "ON h.conversation_id=c.conversation_id AND h.user_id=c.user_id "
                           "WHERE c.conversation_id=? AND coalesce(h.through_id,0)<?",{qint64(room),qint64(id)});
    while (recipients.next()) n.recipients.append(recipients.value(0).toULongLong());
    changes.notices.append(std::move(n));
}

void dropRecord(QSqlDatabase db,Changes &changes,const QString &file,const QString &hash,quint64 owner,qint64 now)
{
    if (scalar(db,"SELECT count(*) FROM messages WHERE file_id=?",{file})) return;
    run(db,"DELETE FROM admin_uploads WHERE file_id=?",{file});
    run(db,"DELETE FROM files WHERE file_id=?",{file});
    changes.owners.insert(owner);
    changes.hashes.insert(hash);
    enqueue(db,hash,now);
}

void fit(QSqlDatabase db,Changes &changes,const FileRecord &file,qint64 cap,qint64 now)
{
    const auto owner=qint64(file.owner);
    auto excess=scalar(db,"SELECT coalesce(sum(bytes),0) FROM (SELECT max(size) AS bytes FROM files "
                          "WHERE owner=? AND complete=1 GROUP BY sha256) owned",{owner})-cap;
    if (excess<=0) return;
    // Never evict the incoming content, even on a same-content upload or
    // plan downgrade. Prefer files with no published message, then oldest.
    auto groups=run(db,"SELECT sha256,max(size) FROM files WHERE owner=? AND complete=1 AND sha256<>? "
                       "GROUP BY sha256 ORDER BY min(orphan_ms) > 0 DESC,max(created_ms),sha256",
                       {owner,file.sha256});
    QStringList selected;
    while (excess>0 && groups.next()) {
        selected.append(groups.value(0).toString());
        excess-=groups.value(1).toLongLong();
    }
    if (excess>0) throw QStringLiteral("Storage limit exceeded.");
    groups.finish();
    for (const auto &hash:selected) {
        auto files=run(db,"SELECT file_id,name FROM files WHERE owner=? AND sha256=? AND complete=1",{owner,hash});
        QList<QPair<QString,QString>> ids;
        while (files.next()) ids.append({files.value(0).toString(),files.value(1).toString()});
        files.finish();
        for (const auto &[id,name]:ids) {
            auto rows=run(db,"SELECT conversation_id,id,text FROM messages WHERE file_id=?",{id});
            QList<QVariantList> messages;
            while (rows.next()) messages.append({rows.value(0),rows.value(1),rows.value(2)});
            rows.finish();
            for (const auto &m:messages)
                expireMessage(db,changes,m[0].toULongLong(),m[1].toULongLong(),name,m[2].toString(),"storage limit",now);
            dropRecord(db,changes,id,hash,file.owner,now);
        }
    }
}
} // namespace

QVariantList volumes(QSqlDatabase db,const QString &root)
{
    try {
        QVariantList volumes;
        for (const auto &folder:folders(db,root,true)) {
            QStorageInfo disk(folder.path);
            const bool ready=online(folder.path) && disk.isReady();
            volumes.append(QVariantMap{{"path",folder.path},{"url",QUrl::fromLocalFile(folder.path)},
                {"effective",ready ? (folder.cap<0 ? folder.used+disk.bytesAvailable()
                     : qMin(folder.cap,folder.used+disk.bytesAvailable())) : folder.used},
                {"constrained",!ready || folder.cap>folder.used+disk.bytesAvailable()},
                {"defaultFolder",folder.key.isEmpty()},{"quota",folder.cap},{"used",folder.used},
                {"disk",disk.rootPath()},{"available",ready?disk.bytesAvailable():-1},
                {"capacity",ready?disk.bytesTotal():-1}});
        }
        return volumes;
    } catch (const QString &) { return {}; }
}

QString selectFolder(QSqlDatabase db,const QString &root,qint64 size,const QString &hash)
{
    if (size<=0 || (!hash.isEmpty() && !digest.match(hash).hasMatch())) return {};
    try {
        const auto list=folders(db,root);
        if (!hash.isEmpty()) {
            auto q=run(db,"SELECT folder FROM files WHERE sha256=? AND complete=1 LIMIT 1",{hash});
            if (q.next()) {
                for (const auto &folder:list)
                    if (folder.key==q.value(0).toString() && online(folder.path)
                        && QFileInfo(blob(folder.path,hash)).size()==size) return folder.path;
                return {};
            }
        }
        for (const auto &folder:list) {
            if (!folder.fits(db,size) || !online(folder.path)) continue;
            const QStorageInfo disk(folder.path);
            const auto partial=folder.path+"/.partial";
            if (disk.isReady() && disk.bytesAvailable()>=size && QDir().mkpath(partial)
                && safeDirectory(folder.path,partial)) return folder.path;
        }
    } catch (const QString &) {}
    return {};
}

QString setFolder(QSqlDatabase db,const QString &root,QString path,qint64 quota,bool create)
{
    try {
        if (quota < -1 || quota>9000000000000000LL || path.isEmpty() || !QDir::isAbsolutePath(path))
            return QStringLiteral("Choose a local folder and a valid limit.");
        path=QDir::cleanPath(path);
        if (create) {
            if (!online(path)) return QStringLiteral("Choose an existing, writable folder.");
            path=QFileInfo(path).canonicalFilePath()+"/QtMeet-blobs";
        }
        path=QDir::cleanPath(path);
        for (const auto &folder:folders(db,root)) {
            if (!create && path==folder.path) {
                run(db,"UPDATE attachment_folders SET quota=? WHERE path=?",{quota,folder.key});
                return {};
            }
#ifdef Q_OS_WIN
            constexpr auto sensitivity=Qt::CaseInsensitive;
#else
            constexpr auto sensitivity=Qt::CaseSensitive;
#endif
            if ((path+"/").startsWith(folder.path+"/",sensitivity) ||
                (folder.path+"/").startsWith(path+"/",sensitivity))
                return QStringLiteral("This folder overlaps an existing attachment folder.");
        }
        if (!create) return QStringLiteral("Folder is no longer configured.");
        if (!QDir().mkpath(path) || !online(path) || !QDir(path).isEmpty())
            return QStringLiteral("QtMeet-blobs must be empty and writable.");
        if (!QDir().mkpath(path+"/.partial")) return QStringLiteral("Cannot create the staging folder.");
        run(db,"INSERT INTO attachment_folders(path,quota,added_ms) VALUES(?,?,?)",
            {path,quota,QDateTime::currentMSecsSinceEpoch()});
        return {};
    } catch (const QString &error) { return error; }
}

void reclaim(QSqlDatabase db,const QString &root,const QStringList &hashes)
{
    for (const auto &hash:hashes) {
        try { unlinkBlob(db,root,hash); }
        catch (const QString &) { /* retry from the committed queue */ }
    }
}

qint64 limit(QSqlDatabase db,UserId owner)
{
    try {
        return scalar(db,"SELECT CASE WHEN u.service='news' THEN 9000000000000000 "
                      "WHEN coalesce(w.until_ms,0)>? THEN p.storage_premium ELSE p.storage_free END "
                      "FROM users u JOIN plan_price p ON p.id=1 LEFT JOIN wallets w ON w.uid=u.id "
                      "WHERE u.id=? AND u.service<>'removed'",{QDateTime::currentMSecsSinceEpoch(),qint64(owner)});
    } catch (const QString &) { return 0; }
}

bool save(QSqlDatabase db,const QString &root,StorageManager &store,const FileRecord &file,bool bill)
{
    if (file.fileId.isEmpty() || !file.complete || !file.size || file.size>quint64(std::numeric_limits<qint64>::max())
        || !digest.match(file.sha256).hasMatch() || QFileInfo(file.blobPath).size()!=qint64(file.size)) return false;
    const auto now=QDateTime::currentMSecsSinceEpoch();
    Changes changes;
    if (!db.transaction()) return false;
    try {
        const auto cap=limit(db,file.owner);
        if (cap<qint64(file.size) || (file.uploadRoom && !chatAccess(db,file.uploadRoom,file.owner,true)))
            throw QStringLiteral("Upload no longer permitted.");
        if (bill && file.adminRoom) {
            run(db,"INSERT INTO admin_uploads(file_id,room) VALUES(?,?)",{file.fileId,qint64(file.adminRoom)});
        } else if (bill && (!accounts::meter(db,file.owner,accounts::attachmentTraffic(file.mime),1,file.size) ||
                   (file.mime.startsWith("video/") && !accounts::meter(db,file.owner,"videos",1,file.size)))) {
            throw QStringLiteral("Network allowance reached.");
        }
        // A second upload may have finished or the admin may have lowered
        // the limit while this file was in flight. Recheck before committing.
        QString key=QStringLiteral(""), path=file.blobPath;
        auto prior=run(db,"SELECT folder,blob_path FROM files WHERE sha256=? AND complete=1 LIMIT 1",{file.sha256});
        const bool duplicate=prior.next();
        if (duplicate) {
            key=prior.value(0).toString();
            path=prior.value(1).toString();
            if (QFileInfo(path).size()!=qint64(file.size)) throw QStringLiteral("Referenced disk is unavailable.");
        }
        prior.finish();
        if (!root.isEmpty()) {
            bool found=false;
            for (const auto &folder:folders(db,root)) {
                if (blob(folder.path,file.sha256)!=file.blobPath) continue;
                found=true;
                if (duplicate) {
                    if (QFileInfo(path)!=QFileInfo(file.blobPath) && safeDirectory(folder.path,folder.path+"/"+file.sha256.left(2)))
                        QFile::remove(file.blobPath);
                } else {
                    key=folder.key;
                    if (!folder.fits(db,qint64(file.size))) {
                        // Reject an in-flight transfer that lost its slot. Queue
                        // failed unlinks for the next cleanup as well.
                        if (safeDirectory(folder.path,folder.path+"/"+file.sha256.left(2)))
                            QFile::remove(file.blobPath);
                        throw QStringLiteral("Attachment folder limit reached.");
                    }
                }
                break;
            }
            if (!found) throw QStringLiteral("Unknown attachment folder.");
        }
        // Attachment IDs are immutable. Changed content always gets a new ID.
        run(db,"INSERT INTO files(file_id,name,mime,sha256,blob_path,size,received,owner,complete,created_ms,orphan_ms,folder,upload_room) "
               "VALUES(?,?,?,?,?,?,?,?,1,?,?,?,?)",{file.fileId,file.name,file.mime,file.sha256,path,
               qint64(file.size),qint64(file.size),qint64(file.owner),file.createdMs ? file.createdMs : now,now,key,qint64(file.uploadRoom)});
        run(db,"DELETE FROM blob_cleanup WHERE sha256=?",{file.sha256});
        fit(db,changes,file,cap,now);
        if (!db.commit()) throw QStringLiteral("Could not commit file.");
    } catch (const QString &error) {
        db.rollback();
        qCWarning(lcStorage) << error;
        try {
            if (!scalar(db,"SELECT count(*) FROM files WHERE sha256=?",{file.sha256}))
                enqueue(db,file.sha256,now+Hour*scalar(db,"SELECT grace_hours FROM plan_price WHERE id=1"));
        } catch (const QString &) {}
        return false;
    }
    changes.owners.insert(file.owner);
    publish(db,root,store,changes);
    return true;
}

bool endMeeting(QSqlDatabase db,const QString &root,StorageManager &store,const QString &meeting)
{
    // Revoke access and remove history atomically. Only unlink unreferenced
    // content after commit, using the same durable retry queue as quota cleanup.
    if (meeting.isEmpty() || !db.transaction()) return false;
    Changes changes;
    qint64 room=0;
    try {
        room=scalar(db,"SELECT t.conversation_id FROM meetings t JOIN conversations c "
            "ON c.id=t.conversation_id WHERE t.meeting_id=? AND c.kind=?",
            {meeting,int(ConversationRecord::Kind::Meeting)});
        if (!room) { db.rollback(); return false; }
        auto files=run(db,"SELECT file_id,sha256,owner FROM files WHERE upload_room=? OR file_id IN "
                       "(SELECT file_id FROM messages WHERE conversation_id=? AND file_id IS NOT NULL)",{room,room});
        QList<QVariantList> candidates;
        while (files.next()) candidates.append({files.value(0),files.value(1),files.value(2)});
        files.finish();
        run(db,"DELETE FROM meetings WHERE meeting_id=?",{meeting});
        run(db,"DELETE FROM reactions WHERE message_id IN (SELECT id FROM messages WHERE conversation_id=?)",{room});
        run(db,"DELETE FROM chat_reads WHERE conversation_id=?",{room});
        run(db,"DELETE FROM audit_deleted WHERE conversation_id=?",{room});
        run(db,"DELETE FROM audit_rooms WHERE conversation_id=?",{room});
        run(db,"DELETE FROM conversations WHERE id=?",{room});
        const auto now=QDateTime::currentMSecsSinceEpoch();
        for (const auto &f:candidates)
            dropRecord(db,changes,f[0].toString(),f[1].toString(),f[2].toULongLong(),now);
        if (!db.commit()) throw QStringLiteral("Could not finish meeting cleanup.");
    } catch (const QString &error) {
        db.rollback();
        qCWarning(lcStorage)<<error;
        return false;
    }
    publish(db,root,store,changes);
    Q_EMIT store.messageChanged(room);
    return true;
}

QVariantMap report(QSqlDatabase db,const QString &root,StorageManager &store,StorageManager::Cleanup mode,qint64 now)
{
    QVariantMap result;
    const bool apply=mode!=StorageManager::Preview;
    bool inTransaction=false;
    try {
        auto settings=run(db,"SELECT meeting_days,grace_hours,cleanup_auto,storage_free,storage_premium FROM plan_price WHERE id=1");
        if (!settings.next()) throw QStringLiteral("Missing storage policy.");
        if (mode==StorageManager::Automatic && !settings.value(2).toBool()) return {};
        const auto meetingCut=now-settings.value(0).toLongLong()*24*Hour;
        const auto graceCut=now-settings.value(1).toLongLong()*Hour;
        result["automatic"]=settings.value(2).toBool();
        result["meetingDays"]=settings.value(0);
        result["graceHours"]=settings.value(1);
        const auto freeCap=settings.value(3).toLongLong(),premiumCap=settings.value(4).toLongLong();
        settings.finish();
        Changes changes;
        struct Candidate { QString id,hash; quint64 owner; qint64 refs=0; };
        QHash<QString,Candidate> files;
        QList<Args> messages;
        // Only finished meetings are eligible. The same file may also appear
        // in a permanent conversation or another meeting still in progress.
        auto ended=run(db,"SELECT m.conversation_id,m.id,m.text,f.name,f.file_id,f.sha256,f.owner "
                          "FROM meetings t JOIN messages m ON m.conversation_id=t.conversation_id "
                          "JOIN files f ON f.file_id=m.file_id WHERE t.active=0 AND t.ended_ms>0 AND t.ended_ms<=? "
                          "AND m.file_id IS NOT NULL",{meetingCut});
        while (ended.next()) {
            messages.append({ended.value(0),ended.value(1),ended.value(2),ended.value(3)});
            const auto id=ended.value(4).toString();
            if (!files.contains(id)) files.insert(id,{id,ended.value(5).toString(),ended.value(6).toULongLong()});
            ++files[id].refs;
        }
        ended.finish();
        auto unused=run(db,"SELECT file_id,sha256,owner FROM files f WHERE orphan_ms>0 AND orphan_ms<=? "
                           "AND NOT EXISTS (SELECT 1 FROM messages m WHERE m.file_id=f.file_id)",{graceCut});
        while (unused.next()) {
            auto id=unused.value(0).toString();
            files.insert(id,{id,unused.value(1).toString(),unused.value(2).toULongLong()});
        }
        unused.finish();
        auto queue=run(db,"SELECT sha256 FROM blob_cleanup WHERE due_ms<=?",{now});
        while (queue.next()) changes.hashes.insert(queue.value(0).toString());
        queue.finish();
        QHash<QString,qint64> removing;
        for (const auto &entry:std::as_const(files)) {
            if (!entry.refs || scalar(db,"SELECT count(*) FROM messages WHERE file_id=?",{entry.id})==entry.refs)
                ++removing[entry.hash];
        }
        qint64 recoverable=0;
        for (auto it=removing.cbegin();it!=removing.cend();++it)
            if (scalar(db,"SELECT count(*) FROM files WHERE sha256=?",{it.key()})==it.value())
                recoverable+=scalar(db,"SELECT max(size) FROM files WHERE sha256=?",{it.key()});
        QFileInfoList temporary;
        for (const auto &folder:folders(db,root)) {
            if (folder.path.isEmpty()) continue;
            for (const auto &hash:std::as_const(changes.hashes))
                if (digest.match(hash).hasMatch())
                    recoverable+=qMax<qint64>(0,QFileInfo(blob(folder.path,hash)).size());
            const auto staging=folder.path+"/.partial";
            // A current process may still have a stalled writer. Only reap temp
            // files left by a prior process and older than the configured grace.
            if (safeDirectory(folder.path,staging)) {
                const auto entries=QDir(staging).entryInfoList(QDir::Files|QDir::NoSymLinks,QDir::Unsorted);
                static const QRegularExpression pattern("^(?:admin|[0-9a-fA-F-]{32,36})-[A-Za-z0-9]{6}$");
                for (const auto &f:entries)
                    if (f.lastModified().toMSecsSinceEpoch()<qMin(graceCut,processStart) && pattern.match(f.fileName()).hasMatch()) {
                        temporary.append(f);
                        recoverable+=f.size();
                    }
            }
        }
        result["messages"]=messages.size();
        result["records"]=files.size();
        result["partials"]=temporary.size();
        result["recoverable"]=recoverable;
        if (apply) {
            if (!db.transaction()) throw QStringLiteral("Could not start cleanup.");
            inTransaction=true;
            for (const auto &m:messages)
                expireMessage(db,changes,m[0].toULongLong(),m[1].toULongLong(),m[3].toString(),m[2].toString(),"meeting retention",now);
            for (const auto &entry:std::as_const(files))
                dropRecord(db,changes,entry.id,entry.hash,entry.owner,now);
            if (!db.commit()) throw QStringLiteral("Could not commit cleanup.");
            inTransaction=false;
            qint64 freed=publish(db,root,store,changes);
            for (const auto &f:temporary)
                if (safeDirectory(QFileInfo(f.absolutePath()).absolutePath(),f.absolutePath()) && QFile::remove(f.absoluteFilePath())) freed+=f.size();
            result["freed"]=freed;
            result["cleaned"]=true;
        }
        if (mode==StorageManager::Automatic) return result;

        // Per-owner totals count each hash once per account. The disk chart
        // groups by hash across owners so it never double counts a shared blob.
        auto media=run(db,"SELECT min(mime),max(size) FROM files WHERE complete=1 GROUP BY sha256");
        qint64 images=0,videos=0,audio=0,other=0;
        while (media.next()) {
            const auto type=media.value(0).toString();
            const auto size=media.value(1).toLongLong();
            if (type.startsWith("image/")) images+=size;
            else if (type.startsWith("video/")) videos+=size;
            else if (type.startsWith("audio/")) audio+=size;
            else other+=size;
        }
        media.finish();
        result["images"]=images; result["videos"]=videos; result["audio"]=audio; result["other"]=other;
        result["total"]=images+videos+audio+other;
        result["folders"]=volumes(db,root);
        QStorageInfo volume(root);
        result["available"]=volume.isValid() ? volume.bytesAvailable() : -1;
        result["capacity"]=volume.isValid() ? volume.bytesTotal() : -1;
        auto users=run(db,"SELECT u.username,u.display_name,coalesce(w.until_ms,0),coalesce(a.used,0),u.service "
                        "FROM users u LEFT JOIN wallets w ON w.uid=u.id LEFT JOIN "
                        "(SELECT owner,sum(bytes) AS used FROM (SELECT owner,sha256,max(size) AS bytes FROM files "
                        "WHERE complete=1 GROUP BY owner,sha256) distinct_files GROUP BY owner) a ON a.owner=u.id "
                        "WHERE u.service='' OR a.used>0 ORDER BY coalesce(a.used,0) DESC,u.id");
        QVariantList list;
        while (users.next()) {
            const auto premium=users.value(2).toLongLong()>now;
            list.append(QVariantMap{{"username",users.value(0)},{"name",users.value(1)},{"premium",premium},
                        {"used",users.value(3).toLongLong()},{"cap",users.value(4).toString()=="news" ? 0 : premium ? premiumCap : freeCap}});
        }
        result["users"]=list;
        return result;
    } catch (const QString &error) {
        if (inTransaction) db.rollback();
        return {{"error",error}};
    }
}
} // namespace qm::attachments
