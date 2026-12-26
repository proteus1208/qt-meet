#include "Accounts.h"
#include "ChatSearch.h"
#include "ChatSpaces.h"
#include <cmath>
#include <QUuid>
#include <QRegularExpression>
#include <QJsonDocument>
#include <QImageReader>
#include <QBuffer>
#include <QSet>
#include "common/Logger.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QSqlRecord>
#include <QDateTime>
#include <QTimeZone>
#include <QRegularExpression>
#include <QFile>
#include <QSet>

namespace qm::accounts {
QStringList schema()
{
    return {
        "ALTER TABLE messages ADD COLUMN recipient BIGINT NOT NULL DEFAULT 0",
        "CREATE TABLE wallets(uid BIGINT PRIMARY KEY REFERENCES users(id), credits BIGINT NOT NULL DEFAULT 0 CHECK(credits>=0),"
        " until_ms BIGINT NOT NULL DEFAULT 0, renewal BIGINT NOT NULL DEFAULT 0, badge TEXT NOT NULL DEFAULT '', tag TEXT NOT NULL DEFAULT '')",
        "CREATE TABLE credit_log(id INTEGER PRIMARY KEY AUTOINCREMENT,uid BIGINT NOT NULL REFERENCES users(id),"
        " delta BIGINT NOT NULL, reason TEXT NOT NULL, stamp BIGINT NOT NULL)",
        "CREATE INDEX credit_history ON credit_log(uid,id)",
        "CREATE TABLE purchase_keys(uid BIGINT NOT NULL, request_id TEXT NOT NULL, PRIMARY KEY(uid,request_id))",
        "CREATE TABLE plan_price(id INTEGER PRIMARY KEY, price BIGINT NOT NULL)",
        "INSERT INTO plan_price VALUES(1,100)",
        "CREATE TABLE free_limits(kind TEXT PRIMARY KEY, unit INTEGER NOT NULL DEFAULT 0, cap BIGINT NOT NULL DEFAULT -1)",
        "INSERT INTO free_limits(kind,unit) VALUES('messages',0),('videos',0),('images',0),('meetings',0),('calls',0),('files',1),('downloads',1)",
        "CREATE TABLE monthly_usage(uid BIGINT NOT NULL REFERENCES users(id), period TEXT NOT NULL,kind TEXT NOT NULL REFERENCES free_limits(kind),"
        " actions BIGINT NOT NULL, volume BIGINT NOT NULL, PRIMARY KEY(uid,period,kind))",
        "CREATE TABLE collectibles(id INTEGER PRIMARY KEY AUTOINCREMENT, title TEXT NOT NULL, asset TEXT NOT NULL, media TEXT NOT NULL, supply BIGINT NOT NULL)",
        "CREATE TABLE inventory(item BIGINT NOT NULL REFERENCES collectibles(id), seller BIGINT NOT NULL, owned BIGINT NOT NULL CHECK(owned>=0),"
        " listed BIGINT NOT NULL CHECK(listed>=0 AND listed<=owned), price BIGINT NOT NULL CHECK(price>=0),PRIMARY KEY(item,seller))",
        "CREATE TABLE custom_emoji(pattern TEXT PRIMARY KEY, glyph TEXT NOT NULL, picture TEXT NOT NULL)"
    };
}
namespace {
using Map=QVariantMap;
using List=QVariantList;
constexpr qint64 month=30LL*86400000;
constexpr qint64 maxPrice=1000000000;
const QString failure=QStringLiteral("Account update failed. No changes were saved.");

QSqlQuery run(QSqlDatabase db,const QString &sql,const List &args={})
{
    QSqlQuery q(db);
    if (q.prepare(sql)) {
        for (auto &v:args) q.addBindValue(v);
        if (q.exec()) return q;
    }
    qCWarning(lcStorage) << "Account query failed" << q.lastError().databaseText();
    throw failure;
}
List rows(QSqlDatabase db,const QString &sql,const List &args={})
{
    auto q=run(db,sql,args);
    List result;
    const auto fields=q.record();
    while (q.next()) {
        Map row;
        for (int i=0;i<fields.count();++i) row[fields.fieldName(i)]=q.value(i);
        result.append(row);
    }
    if (q.lastError().isValid()) throw failure;
    return result;
}
QVariant value(QSqlDatabase db,const QString &sql,const List &args={})
{
    auto q=run(db,sql,args);
    if (q.next()) return q.value(0);
    if (q.lastError().isValid()) throw failure;
    return {};
}
qint64 number(const Map &r,const QString &name,qint64 low,qint64 high)
{
    bool ok=false;
    const auto n=r.value(name).toString().toLongLong(&ok);
    if (!ok || n<low || n>high) throw QString("Invalid %1. Use a whole number from %2 to %3.").arg(name).arg(low).arg(high);
    return n;
}
// All balance and ledger operations are integral hundredths. Plan and
// marketplace prices remain denominated in whole credits.
qint64 hundredths(const Map &r)
{
    if (r.contains("hundredths")) return number(r,"hundredths",1,maxPrice*100);
    const auto text=r.value("amount").toString();
    static const QRegularExpression money("^[0-9]{1,10}([.][0-9]{1,2})?$");
    if (!money.match(text).hasMatch()) throw QString("Use at most two decimal places.");
    const auto n=text.section('.',0,0).toLongLong()*100+text.section('.',1,1).leftJustified(2,'0').toInt();
    if (n<1 || n>maxPrice*100) throw QString("Invalid credit amount.");
    return n;
}
QString coinText(qint64 n) {
    return QString::number(n/100)+(n%100 ? QString(".%1").arg(n%100,2,10,QLatin1Char('0')) : QString());
}
void ensureWallet(QSqlDatabase db,qint64 uid)
{
    run(db,"INSERT INTO wallets(uid) SELECT id FROM users WHERE id=? AND service='' ON CONFLICT DO NOTHING",{uid});
    if (!value(db,"SELECT 1 FROM wallets WHERE uid=?",{uid}).isValid()) throw QString("Select a user account.");
}
bool supportedEmoji(const QString &glyph)
{
    static const auto symbols=[] {
        QSet<QString> set;
        QFile f(":/reactions.txt");
        if (f.open(QIODevice::ReadOnly)) while (!f.atEnd()) set.insert(QString::fromUtf8(f.readLine().trimmed()));
        return set;
    }();
    return !glyph.isEmpty() && symbols.contains(glyph);
}
// Period identifiers are UTC millisecond timestamps, not calendar months.
// The serialized database worker advances the anchor only once per cycle.
qint64 cycleStart(QSqlDatabase db,qint64 uid,qint64 now)
{
    auto anchor=value(db,"SELECT cycle_start FROM wallets WHERE uid=?",{uid});
    if (!anchor.isValid()) ensureWallet(db,uid);
    qint64 start=anchor.toLongLong();
    if (start<=0 || start>now || now-start>=month) {
        start=start>0 && now>=start ? start+((now-start)/month)*month : now;
        run(db,"UPDATE wallets SET cycle_start=? WHERE uid=?",{start,uid});
    }
    return start;
}

// The original four bits exempt whole groups. Extra bits exempt individual
// services. A database with only the old bits keeps exactly the same policy.
struct TrafficRule { const char *key; int group; int bit; };
constexpr TrafficRule rules[]={
    {"messages",1,16}, {"images",1,32}, {"videos",1,64}, {"files",1,128},
    {"folderVideo",2,256}, {"downloads",2,512}, {"channels",4,4},
    {"calls",8,1024}, {"meetings",8,2048}
};

Map countedTraffic(int mask)
{
    Map counted;
    for (const auto &rule:rules) counted[rule.key]=!(mask & (rule.group | rule.bit));
    return counted;
}

int trafficMask(const Map &counted)
{
    if (counted.size()!=qsizetype(std::size(rules))) throw failure;
    int mask=0;
    for (const auto &rule:rules) {
        const auto value=counted.value(rule.key);
        if (value.typeId()!=QMetaType::Bool) throw failure;
        if (!value.toBool()) mask |= rule.bit;
    }
    // Retain the compact group representation for older client summaries.
    for (int group:{1,2,8}) {
        int bits=0;
        for (const auto &rule:rules) if (rule.group==group) bits |= rule.bit;
        if ((mask & bits)==bits) mask=(mask & ~bits) | group;
    }
    return mask;
}

bool exempt(int mask,const QString &category)
{
    for (const auto &rule:rules)
        if (category==QLatin1String(rule.key)) return mask & (rule.group | rule.bit);
    return false;
}

// Images and videos are subsets of uploads. Count each transferred byte once.
qint64 networkUsage(QSqlDatabase db,qint64 uid,const QString &key)
{
    return value(db,"SELECT coalesce(sum(volume),0) FROM monthly_usage WHERE uid=? AND period=? "
                    "AND kind IN ('files','downloads','calls','meetings','messages','chat_downloads','channels')",{uid,key}).toLongLong();
}

List receipts(QSqlDatabase db,qint64 owner)
{
    return rows(db,"SELECT r.item,r.quantity,r.received_ms,r.sender_id,u.username,u.display_name AS sender FROM gift_receipts r "
                   "JOIN users u ON u.id=r.sender_id WHERE owner_id=? ORDER BY r.id DESC LIMIT 500",{owner});
}

// Spend untracked copies first, then the oldest gifts. A resale never passes
// the former owner's personal receipt to the new owner.
void trimReceipts(QSqlDatabase db,qint64 owner,qint64 item)
{
    auto keep=value(db,"SELECT owned FROM inventory WHERE seller=? AND item=?",{owner,item}).toLongLong();
    for (const auto &entry:rows(db,"SELECT id,quantity FROM gift_receipts WHERE owner_id=? AND item=? ORDER BY id DESC",{owner,item})) {
        const auto receipt=entry.toMap();
        const auto count=receipt["quantity"].toLongLong();
        if (!keep) run(db,"DELETE FROM gift_receipts WHERE id=?",{receipt["id"]});
        else if (keep<count) run(db,"UPDATE gift_receipts SET quantity=? WHERE id=?",{keep,receipt["id"]});
        keep=qMax<qint64>(0,keep-count);
    }
}

// Only new, owner-created children inherit multi-group membership. Existing
// directory links retain their original independent access controls.
List collections(QSqlDatabase db,qint64 uid)
{
    auto q=run(db,R"(SELECT c.id,c.title,c.private,c.owner_id,u.display_name,m.uid,s.conversation_id,c.handle
        FROM collections c JOIN users u ON u.id=c.owner_id AND u.service=''
        LEFT JOIN collection_members m ON m.collection_id=c.id AND m.uid=?
        LEFT JOIN collection_chats a ON a.collection_id=c.id
        LEFT JOIN chat_spaces s ON s.conversation_id=a.chat_id AND s.archived=0 AND (s.hidden=0 OR EXISTS
            (SELECT 1 FROM conversation_members x WHERE x.user_id=? AND x.conversation_id=s.conversation_id))
        WHERE c.private=0 OR c.owner_id=? OR m.uid IS NOT NULL
        ORDER BY c.id DESC,s.conversation_id)",{uid,uid,uid});
    List result,ids;
    Map group;
    auto flush=[&] {
        if (group.isEmpty()) return;
        group["chats"]=ids;
        if (group["mine"].toBool() || group["following"].toBool())
            group["tabs"]=rows(db,"SELECT u.id,u.username,u.display_name FROM collection_tabs t JOIN users u ON u.id=t.uid WHERE t.collection_id=? AND u.approved=1 AND u.service='' ORDER BY lower(u.display_name)",{group["id"]});
        if (group["mine"].toBool())
            group["members"]=rows(db,"SELECT u.id,u.username,u.display_name FROM collection_members m JOIN users u ON u.id=m.uid WHERE m.collection_id=? AND u.service='' ORDER BY lower(u.display_name)",{group["id"]});
        result.append(group);
        ids.clear();
    };
    while (q.next()) {
        if (group.value("id")!=q.value(0)) {
            flush();
            group={{"id",q.value(0)},{"title",q.value(1)},{"hidden",q.value(2).toBool()},{"handle",q.value(7)},
                   {"mine",q.value(3).toLongLong()==uid},{"owner",q.value(4)},{"following",!q.value(5).isNull()}};
        }
        if (!q.value(6).isNull()) ids.append(q.value(6));
    }
    flush();
    return result;
}

void editCollection(QSqlDatabase db,qint64 uid,const Map &request)
{
    auto id=request.value("id").toLongLong();
    const auto action=request.value("action").toString();
    const auto denied=QStringLiteral("This multi-group is unavailable.");
    auto join=[&](qint64 peer) {
        run(db,"INSERT INTO collection_members VALUES(?,?) ON CONFLICT DO NOTHING",{id,peer});
        run(db,"INSERT INTO conversation_members(conversation_id,user_id) SELECT conversation_id,? FROM chat_spaces WHERE parent_group=? ON CONFLICT DO NOTHING",{peer,id});
    };
    auto leave=[&](qint64 peer) {
        if (!value(db,"SELECT 1 FROM collection_members WHERE collection_id=? AND uid=?",{id,peer}).toBool()) throw denied;
        for (const auto table:{"chat_writers","chat_reads","conversation_members"})
            run(db,QString("DELETE FROM %1 WHERE user_id=? AND conversation_id IN (SELECT conversation_id FROM chat_spaces WHERE parent_group=?)").arg(table),{peer,id});
        run(db,"DELETE FROM collection_tabs WHERE collection_id=? AND uid=?",{id,peer});
        run(db,"DELETE FROM collection_members WHERE collection_id=? AND uid=?",{id,peer});
    };
    if (action=="follow") {
        if (!value(db,"SELECT 1 FROM collections WHERE id=? AND private=0 AND owner_id<>?",{id,uid}).toBool()) throw denied;
        return join(uid);
    }
    if (action=="leave" || action=="unfollow") return leave(uid);
    if (id && value(db,"SELECT owner_id FROM collections WHERE id=?",{id}).toLongLong()!=uid) throw denied;
    if (id && (action=="tab" || action=="untab")) {
        const auto peer=request.value("peer").toLongLong();
        if (action=="untab") run(db,"DELETE FROM collection_tabs WHERE collection_id=? AND uid=?",{id,peer});
        else if (!run(db,"INSERT INTO collection_tabs SELECT collection_id,uid FROM collection_members WHERE collection_id=? AND uid=? ON CONFLICT DO NOTHING",{id,peer}).numRowsAffected())
            throw QString("Choose a member without a tab.");
        return;
    }
    if (id && action=="remove") return leave(request.value("peer").toLongLong());
    if (id && action=="delete") {
        run(db,"DELETE FROM collections WHERE id=?",{id});
        return;
    }
    const auto title=request.value("title").toString().simplified();
    auto handle=request.value("handle").toString().trimmed().toLower();
    if (handle.startsWith('@')) handle.remove(0,1);
    if (handle.isEmpty()) handle=QStringLiteral("");
    static const QRegularExpression valid("^[a-z][a-z0-9_]{2,31}$");
    if (action!="save" || title.isEmpty() || title.size()>80) throw QString("Enter a name of 1–80 characters.");
    if (!handle.isEmpty() && !valid.match(handle).hasMatch()) throw QString("Enter a valid ID.");
    if (!request.value("chats").toList().isEmpty()) throw QString("Create new groups or channels inside the multi-group.");
    const auto error=identityError(db,handle,title,0,id);
    if (!error.isEmpty()) throw error;
    const int hidden=request.value("hidden").toBool();
    if (id)
        run(db,"UPDATE collections SET title=?,private=?,handle=? WHERE id=?",{title,hidden,handle,id});
    else {
        if (value(db,"SELECT count(*) FROM collections WHERE owner_id=?",{uid}).toInt()>=100) throw QString("Multi-group limit reached.");
        id=value(db,"INSERT INTO collections(owner_id,title,private,handle) VALUES(?,?,?,?) RETURNING id",{uid,title,hidden,handle}).toLongLong();
    }
    auto names=request.value("invitees").toStringList();
    if (!request.value("invite").toString().isEmpty()) names.append(request["invite"].toString());
    if (names.size()>50) throw QString("Select up to 50 people at a time.");
    for (auto name:names) {
        if (name.startsWith('@')) name.remove(0,1);
        const auto peer=value(db,"SELECT id FROM users WHERE lower(username)=lower(?) AND approved=1 AND service='' AND id<>? "
                              "AND NOT EXISTS(SELECT 1 FROM blocked_peers WHERE user_id=users.id AND peer=?)",{name,uid,uid});
        if (!peer.isValid()) throw QString("Check the member username.");
        join(peer.toLongLong());
    }
}

List publications(QSqlDatabase db,qint64 owner)
{
    auto list=rows(db,"SELECT id,title,body,attachments,updated_ms FROM notices WHERE badge_user=? ORDER BY position,updated_ms DESC,id DESC",{owner});
    for (auto &entry:list) {
        auto item=entry.toMap();
        item["attachments"]=QJsonDocument::fromJson(item["attachments"].toByteArray()).toVariant().toList();
        entry=item;
    }
    return list;
}

// Recalculate from durable, non-overlapping inputs. Changing the rates does
// not rewrite balances, usage records or the member's subscription.
Map level(QSqlDatabase db,qint64 uid)
{
    auto q=run(db,R"(SELECT focus_seconds,prior_bytes+
        (SELECT coalesce(sum(volume),0) FROM monthly_usage WHERE uid=u.id AND kind NOT IN ('images','videos')),
        (SELECT coalesce(sum(-delta),0) FROM credit_log WHERE uid=u.id AND delta<0 AND reason NOT LIKE 'Sent to %'),
        p.xp_hour,p.xp_gb,p.xp_coin FROM users u CROSS JOIN plan_price p WHERE u.id=? AND p.id=1)",{uid});
    if (!q.next()) return {};
    const double xp=q.value(0).toDouble()*q.value(3).toDouble()/3600.
        + q.value(1).toDouble()*q.value(4).toDouble()/1e9 + q.value(2).toDouble()*q.value(5).toDouble()/100.;
    // Level n costs 100*n XP. The closed form avoids a loop for large balances.
    const qint64 n=qint64((1.+std::sqrt(1.+xp*0.08))/2.);
    return {{"number",n},{"xp",xp},{"progress",xp-50.*n*(n-1)},{"needed",100.*n}};
}

Map snapshot(QSqlDatabase db,qint64 uid,qint64 now)
{
    Map out;
    if (uid) {
        auto wallet=rows(db,"SELECT credits,until_ms,renewal,badge,tag FROM wallets WHERE uid=?",{uid});
        if (!wallet.isEmpty()) { out=wallet.first().toMap(); out["credits"]=out["credits"].toLongLong()/100.; }
        const auto rights=rows(db,"SELECT role_name,can_group,can_channel,organization,is_admin FROM users WHERE id=?",{uid});
        if (!rights.isEmpty()) out["permissions"]=rights.first();
        out["premium"]=out.value("until_ms").toLongLong()>now;
        out["receipts"]=receipts(db,uid);
        out["awards"]=publications(db,uid);
        out["level"]=level(db,uid);
        out["collections"]=collections(db,uid);
        out["history"]=rows(db,"SELECT delta/100.0 AS delta,reason,stamp FROM credit_log WHERE uid=? ORDER BY id DESC LIMIT 30",{uid});
    }
    const auto plan=rows(db,"SELECT price,monthly_bytes,shared_mode,reset_price,free_mask,storage_free,storage_premium,meeting_days,grace_hours,cleanup_auto,pins_free,pins_premium,net_premium,badge_free,badge_premium,frame_premium,announcement,credit_fee,xp_hour,xp_gb,xp_coin FROM plan_price WHERE id=1").first().toMap();
    const auto board=publications(db,0);
    out["xpHour"]=plan["xp_hour"];
    out["xpGB"]=plan["xp_gb"];
    out["xpCoin"]=plan["xp_coin"];
    out["notices"]=board;
    // Keep the title available to clients with the original single-line header.
    out["announcement"]=board.isEmpty() ? QStringLiteral("") : board.first().toMap()["title"].toString();
    out["creditFee"]=plan["credit_fee"];
    out["resetPrice"]=plan["reset_price"];
    const int mask=plan["free_mask"].toInt();
    out["freeMask"]=mask & 15;
    out["countedTraffic"]=countedTraffic(mask);
    out["adminId"]=value(db,"SELECT id FROM users WHERE service='news'");
    out["price"]=plan["price"];
    out["monthlyBytes"]=plan["monthly_bytes"];
    out["premiumBytes"]=plan["net_premium"];
    out["freePins"]=plan["pins_free"];
    out["premiumPins"]=plan["pins_premium"];
    out["freeBadge"]=plan["badge_free"].toBool();
    out["premiumBadge"]=plan["badge_premium"].toBool();
    out["premiumFrame"]=plan["frame_premium"].toBool();
    const bool premium=out.value("premium").toBool();
    out["pinLimit"]=plan[premium?"pins_premium":"pins_free"];
    out["networkLimit"]=plan[premium?"net_premium":"monthly_bytes"];
    out["allowBadge"]=plan[premium?"badge_premium":"badge_free"].toBool();
    out["storageFree"]=plan["storage_free"];
    out["storagePremium"]=plan["storage_premium"];
    out["meetingDays"]=plan["meeting_days"];
    out["graceHours"]=plan["grace_hours"];
    out["cleanupAuto"]=plan["cleanup_auto"].toBool();
    if (uid) {
        out["storageLimit"]=plan[out["premium"].toBool() ? "storage_premium" : "storage_free"];
        out["storageUsed"]=value(db,"SELECT coalesce(sum(bytes),0) FROM (SELECT max(size) AS bytes FROM files "
                                    "WHERE owner=? AND complete=1 GROUP BY sha256) usage_rows",{uid}).toLongLong();
    }
    out["sharedMode"]=plan["shared_mode"].toBool();
    const auto start=uid ? cycleStart(db,uid,now) : now;
    const auto key=QString::number(start);
    out["period"]=key;
    out["refreshAt"]=start+month;
    out["networkUsed"]=networkUsage(db,uid,key);
    out["limits"]=rows(db,"SELECT l.kind,l.unit,l.cap,coalesce(m.actions,0) AS actions,coalesce(m.volume,0) AS volume FROM free_limits l "
        "LEFT JOIN monthly_usage m ON m.kind=l.kind AND m.uid=? AND m.period=? ORDER BY l.kind",{uid,key});
    Map badges;
    Map avatars;
    for (const auto &entry:rows(db,"SELECT id,avatar_rev FROM users WHERE service='' AND (avatar<>'' OR avatar_frame<>'' OR avatar_custom<>'') AND approved=1")) {
        const auto row=entry.toMap();
        avatars.insert(row["id"].toString(),row["avatar_rev"]);
    }
    out["avatars"]=avatars;
    for (const auto &entry:rows(db,"SELECT uid,tag,badge,until_ms FROM wallets WHERE tag<>'' OR badge<>'' OR until_ms>?",{now})) {
        auto b=entry.toMap();
        const bool active=b.take("until_ms").toLongLong()>now;
        b["premium"]=active;
        b["frame"]=active && plan["frame_premium"].toBool();
        if (!plan[active?"badge_premium":"badge_free"].toBool()) b.remove("badge");
        if (active || !b["badge"].toString().isEmpty() || !b["tag"].toString().isEmpty()) badges.insert(b["uid"].toString(),b);
    }
    for (const auto &entry:rows(db,"SELECT id,role_name,is_admin FROM users WHERE (role_name<>'' OR is_admin=1) AND approved=1 AND service=''")) {
        const auto row=entry.toMap();
        const auto key=row["id"].toString();
        auto b=badges[key].toMap();
        b["role"]=row["role_name"];
        if (row["is_admin"].toBool()) b["authority"]="Admin";
        badges[key]=b;
    }
    if (out["adminId"].toLongLong()>0)
        badges[out["adminId"].toString()]=Map{{"authority",QStringLiteral("Super Admin")}};
    out["newsId"]=value(db,"SELECT coalesce((SELECT conversation_id FROM chat_spaces WHERE owner_id=? LIMIT 1),0)",{out["adminId"]});
    out["badges"]=badges;
    out["emoji"]=rows(db,"SELECT pattern,glyph,picture FROM custom_emoji ORDER BY pattern");
    out["items"]=rows(db,"SELECT c.id,c.title,c.asset,c.media,c.supply,c.original_price,coalesce(i.owned,0) AS owned,coalesce(i.listed,0) AS listed,coalesce(i.price,0) AS price "
        "FROM collectibles c LEFT JOIN inventory i ON i.item=c.id AND i.seller=? ORDER BY c.id DESC",{uid});
    out["offers"]=rows(db,"SELECT i.item,i.seller,i.listed,i.price,coalesce(u.display_name,'QtMeet') AS name FROM inventory i "
        "LEFT JOIN users u ON u.id=i.seller WHERE i.listed>0 ORDER BY i.price,i.seller");
    return out;
}
} // namespace

QString attachmentTraffic(const QString &mime,bool download)
{
    if (mime.startsWith("image/",Qt::CaseInsensitive)) return download ? "image_download" : "image_upload";
    if (mime.startsWith("video/",Qt::CaseInsensitive)) return download ? "video_download" : "video_upload";
    return download ? "chat_downloads" : "files";
}

bool meter(QSqlDatabase db,UserId user,const QString &traffic,qint64 count,qint64 bytes,bool checkOnly)
{
    if (!user || count<0 || bytes<0) return false;
    // A preview uses the channel budget, but unlike an RTP batch it has
    // not been sent yet. Never charge for a denied thumbnail request.
    const bool preview=traffic=="channel_preview";
    // Classify exemptions separately from the existing accounting buckets.
    // Image/video bytes are included once in the upload or download total.
    QString kind=traffic,category=traffic;
    if (preview) kind=category="channels";
    else if (traffic=="folderVideo") kind="downloads";
    else if (traffic=="chat_downloads") category="files";
    else if (traffic=="image_upload" || traffic=="video_upload" ||
             traffic=="image_download" || traffic=="video_download") {
        kind=traffic.endsWith("_upload") ? "files" : "chat_downloads";
        category=traffic.startsWith("image_") ? "images" : "videos";
    }
    const qint64 uid=user;
    try {
        const auto service=value(db,"SELECT service FROM users WHERE id=?",{uid}).toString();
        if (!service.isEmpty()) return service=="news" || service=="bot";
        const auto key=QString::number(cycleStart(db,uid,QDateTime::currentMSecsSinceEpoch()));
        auto q=run(db,"SELECT l.unit,l.cap,coalesce(m.actions,0),coalesce(m.volume,0),coalesce(w.until_ms,0),p.free_mask,p.monthly_bytes,p.shared_mode,p.net_premium FROM free_limits l JOIN plan_price p ON p.id=1 "
            "JOIN users u ON u.id=? LEFT JOIN wallets w ON w.uid=u.id LEFT JOIN monthly_usage m ON m.uid=u.id AND m.period=? AND m.kind=l.kind WHERE l.kind=?",
            {uid,key,kind});
        if (!q.next()) return false;
        if (exempt(q.value(5).toInt(),category)) return true;
        const bool combined=q.value(7).toBool() || q.value(4).toLongLong()>QDateTime::currentMSecsSinceEpoch();
        const bool free=q.value(4).toLongLong()<=QDateTime::currentMSecsSinceEpoch();
        const bool volume=combined || q.value(0).toBool();
        const qint64 cap=q.value(!free ? 8 : combined?6:1).toLongLong();
        qint64 used=q.value(volume?3:2).toLongLong();
        q.finish();
        const bool charge=!combined || (kind!="images" && kind!="videos");
        if (combined && charge && cap>=0) used=networkUsage(db,uid,key);
        const bool exceeded=charge && cap>=0 && (volume || count) &&
            (used>=cap || (volume?bytes:count)>cap-used);
        // Live RTP is counted in short batches. Record the final batch even on cutoff.
        const bool live=kind=="calls" || kind=="meetings" || traffic=="channels";
        if (exceeded && (checkOnly || count || !volume || !live)) return false;
        if (!checkOnly && (count || bytes))
            run(db,"INSERT INTO monthly_usage(uid,period,kind,actions,volume) VALUES(?,?,?,?,?) ON CONFLICT(uid,period,kind) "
                "DO UPDATE SET actions=monthly_usage.actions+excluded.actions,volume=monthly_usage.volume+excluded.volume",{uid,key,kind,count,bytes});
        return !exceeded;
    } catch (const QString &) { return false; }
}

Change execute(QSqlDatabase db,UserId user,const Map &r,bool admin)
{
    Change result;
    QStringList removedAssets;
    if (!db.transaction()) { result.error=failure; return result; }
    try {
        const qint64 uid=user, now=QDateTime::currentMSecsSinceEpoch();
        const auto op=r.value("op","STATUS").toString();
        if (!uid && !admin) throw failure;
        // A status request with a peer returns only that public portrait. Never
        // include every user's image in each wallet and metering refresh.
        if (op=="STATUS" && r.value("recipient").toLongLong()>0) {
            const auto peer=r.value("recipient").toLongLong();
            auto q=run(db,"SELECT avatar,avatar_frame,avatar_custom FROM users WHERE id=? AND service='' AND approved=1",{peer});
            if (q.next()) {
                result.state["picture"]=q.value(0).toString();
                auto overlay=QJsonDocument::fromJson(q.value(1).toByteArray()).toVariant().toMap();
                const auto custom=QJsonDocument::fromJson(q.value(2).toByteArray()).toVariant().toMap();
                if (overlay.value("preset").toInt()==12) overlay=custom;
                result.state["overlay"]=overlay;
                if (uid==peer && overlay.value("preset").toInt()!=12 && !custom.isEmpty())
                    result.state["savedFrame"]=custom;
            }
            q.finish();
            if (!db.commit()) throw failure;
            return result;
        }
        if (uid) ensureWallet(db,uid);
        const auto price=value(db,"SELECT price FROM plan_price WHERE id=1").toLongLong();
        auto changeCredits=[&](qint64 id,qint64 delta,const QString &reason,bool fractional=false) {
            if (!fractional) delta*=100;
            if (run(db,"UPDATE wallets SET credits=credits+? WHERE uid=? AND credits>=? AND credits<=?",
                    {delta,id,qMax<qint64>(0,-delta),900000000000000000LL-qMax<qint64>(0,delta)}).numRowsAffected()!=1)
                throw QString("Insufficient credits or balance limit reached.");
            run(db,"INSERT INTO credit_log(uid,delta,reason,stamp) VALUES(?,?,?,?)",{id,delta,reason,now});
        };
        auto notify=[&](qint64 target,const QString &message,const QString &kind=QStringLiteral("")) {
            auto q=run(db,"INSERT INTO messages(conversation_id,from_user,text,timestamp_ms,recipient,transfer_kind) "
                "SELECT s.conversation_id,u.id,?,?,?,? FROM chat_spaces s JOIN users u ON s.owner_id=u.id WHERE u.service='news' "
                "RETURNING id,conversation_id,from_user",{message,now,target,kind});
            if (!q.next()) throw QString("Admin news is unavailable.");
            proto::ChatEvt evt;
            evt.set_message_id(q.value(0).toULongLong());
            evt.set_conversation_id(q.value(1).toULongLong());
            evt.set_from_user_id(q.value(2).toULongLong());
            evt.set_from_display_name("Admin");
            evt.set_space_title("Admin news");
            evt.set_timestamp_ms(now);
            evt.set_text(message.toStdString());
            evt.set_transfer_kind(kind.toStdString());
            result.notices.append({UserId(target),evt});
        };
        auto extend=[&](qint64 target,qint64 expiry,qint64 renewal) {
            run(db,"UPDATE wallets SET until_ms=?,renewal=?,reminded_until=0 WHERE uid=?",{expiry,renewal,target});
            if (!expiry) {
                const int cap=value(db,"SELECT pins_free FROM plan_price WHERE id=1").toInt();
                if (cap>=0) {
                    const auto excess=rows(db,
                        "SELECT id,conversation_id FROM (SELECT m.id,m.conversation_id,"
                        "row_number() OVER(PARTITION BY m.conversation_id ORDER BY m.pin_rank,m.id DESC) AS pos "
                        "FROM messages m LEFT JOIN cleared_chats c ON c.user_id=m.pinned_by AND c.conversation_id=m.conversation_id "
                        "WHERE m.pinned_by=? AND m.pinned=1 AND m.deleted=0 AND m.id>coalesce(c.through_id,0)) ranked WHERE pos>?",
                        {target,cap});
                    for (const auto &entry:excess) {
                        const auto row=entry.toMap();
                        run(db,"UPDATE messages SET pinned=0,pinned_by=0,pin_rank=-1 WHERE id=?",{row["id"]});
                        result.removedPins.append({row["conversation_id"].toULongLong(),row["id"].toULongLong()});
                    }
                }
            }
            notify(target,expiry ? QString("Premium active until %1 UTC.").arg(QDateTime::fromMSecsSinceEpoch(expiry,QTimeZone::UTC).toString("dd MMM yyyy, HH:mm"))
                                 : QString("Your Premium membership ended. Free plan limits now apply."));
            result.broadcast=true;
        };
        // A Wallet refresh can race the 30-second timer. Settle before returning
        // the plan so the client never trims paid pins during a successful renewal.
        if ((admin && op=="TICK") || (op=="STATUS" && uid)) {
            QString due="SELECT uid,until_ms,renewal,credits FROM wallets WHERE until_ms>0 AND until_ms<=?";
            List args{now};
            if (op=="STATUS") { due+=" AND uid=?"; args.append(uid); }
            for (const auto &entry:rows(db,due,args)) {
                const auto wallet=entry.toMap();
                const auto target=wallet["uid"].toLongLong();
                if (run(db,"UPDATE wallets SET until_ms=0 WHERE uid=? AND until_ms=?",
                        {target,wallet["until_ms"]}).numRowsAffected()!=1) continue;
                const auto agreed=wallet["renewal"].toLongLong();
                if (agreed>=price && wallet["credits"].toLongLong()>=price*100) {
                    changeCredits(target,-price,"Premium renewal");
                    extend(target,now+month,agreed);
                } else {
                    extend(target,0,0);
                    if (agreed) notify(target,agreed<price ? "Renewal stopped because the price increased." : "Renewal stopped because your balance was too low.");
                }
            }
        }
        if (op=="STATUS") {
            // Return the caller's own snapshot below.
        } else if (admin && op=="BULK") {
            const auto action=r["action"].toString();
            QSet<qint64> selected;
            List changed;
            QStringList owners;
            const auto confirmed=r["confirmed"].toStringList();
            for (const auto &raw:r["ids"].toList()) {
                const auto id=raw.toLongLong();
                if (!id || selected.contains(id) || !value(db,"SELECT 1 FROM users WHERE id=? AND service=''",{id}).isValid())
                    throw QString("The selection changed. Refresh Users and try again.");
                selected.insert(id);
                if (action=="ACTIVATE") {
                    run(db,"UPDATE users SET approved=1,restricted_until=0 WHERE id=?",{id});
                    run(db,"INSERT INTO conversation_members(conversation_id,user_id) SELECT s.conversation_id,? FROM chat_spaces s "
                           "JOIN users u ON u.id=s.owner_id WHERE u.service='news' ON CONFLICT DO NOTHING",{id});
                } else if (action=="RESET") {
                    const auto key=QString::number(cycleStart(db,id,now));
                    run(db,"UPDATE users SET prior_bytes=prior_bytes+? WHERE id=?",{networkUsage(db,id,key),id});
                    run(db,"DELETE FROM monthly_usage WHERE uid=? AND period=?",{id,key});
                    run(db,"UPDATE wallets SET cycle_start=? WHERE uid=?",{now,id});
                    notify(id,"An administrator restored your network allowance. Your next refresh is in 30 days.");
                } else if (action=="CHECK" || action=="DELETE" || action=="SKIP") {
                    const auto rooms=rows(db,"SELECT s.conversation_id,s.title,u.username FROM chat_spaces s JOIN users u ON u.id=s.owner_id WHERE s.owner_id=? ORDER BY s.conversation_id",{id});
                    if (!rooms.isEmpty() && action=="SKIP") continue;
                    for (const auto &source:rooms) {
                        const auto room=source.toMap();
                        const auto chat=room["conversation_id"].toLongLong();
                        const auto summary=QString("@%1 · %2 (#%3)").arg(room["username"].toString(),room["title"].toString()).arg(chat);
                        owners.append(summary);
                        if (action=="CHECK") continue;
                        if (!confirmed.contains(summary)) throw QString("Ownership changed. Review the selection again.");
                        if (!archiveMessages(db,chat,0,0)) throw failure;
                        run(db,"DELETE FROM reactions WHERE message_id IN (SELECT id FROM messages WHERE conversation_id=?)",{chat});
                        run(db,"DELETE FROM chat_reads WHERE conversation_id=?",{chat});
                        run(db,"DELETE FROM conversations WHERE id=?",{chat});
                    }
                    if (action=="CHECK") continue;
                    for (const auto &gift:rows(db,"SELECT item,owned FROM inventory WHERE seller=? AND owned>0",{id})) {
                        const auto item=gift.toMap();
                        if (run(db,"UPDATE inventory SET owned=owned+? WHERE item=? AND seller=0",{item["owned"],item["item"]}).numRowsAffected()!=1)
                            throw failure;
                    }
                    run(db,"DELETE FROM gift_receipts WHERE owner_id=?",{id});
                    run(db,"DELETE FROM inventory WHERE seller=?",{id});
                    run(db,"DELETE FROM wallets WHERE uid=?",{id});
                    run(db,"DELETE FROM chat_applications WHERE user_id=?",{id});
                    run(db,"DELETE FROM chat_writers WHERE user_id=?",{id});
                    run(db,"DELETE FROM conversation_members WHERE user_id=? AND conversation_id IN (SELECT conversation_id FROM chat_spaces)",{id});
                    // Keep an inert author id for historical messages and the audit trail.
                    run(db,"UPDATE users SET username=?,display_name='Deleted account',approved=0,service='removed',"
                           "restricted_until=-1,birthday='',can_group=0,can_channel=0,password_hash=?,salt=? WHERE id=?",
                        {"removed_"+QUuid::createUuid().toString(QUuid::Id128),QByteArray("disabled"),QByteArray("disabled"),id});
                } else throw failure;
                changed.append(id);
            }
            result.state={{"changed",changed},{"owners",owners}};
            result.broadcast=action=="DELETE" || action=="SKIP";
        } else if (admin && !uid && op=="EXPIRE_INACTIVE") {
            // Compare calendar years, including leap years. Never expire service
            // identities, currently signed-in members or an undated account.
            const auto cutoff=QDateTime::fromMSecsSinceEpoch(now,QTimeZone::utc()).addYears(-2).toMSecsSinceEpoch();
            const auto online=r.value("online").toStringList();
            QStringList hashes;
            List expired;
            const auto inactive=rows(db,"SELECT id FROM users WHERE service='' AND created_ms>0 AND created_ms<=? AND last_use<=? AND last_active_ms<=? ORDER BY id LIMIT 100",
                                     {cutoff,cutoff,cutoff});
            for (const auto &entry:inactive) {
                const auto id=entry.toMap()["id"].toLongLong();
                if (online.contains(QString::number(id))) continue;
                for (const auto &g:rows(db,"SELECT item,owned FROM inventory WHERE seller=? AND owned>0",{id})) {
                    const auto gift=g.toMap();
                    if (run(db,"UPDATE inventory SET owned=owned+? WHERE item=? AND seller=0",{gift["owned"],gift["item"]}).numRowsAffected()!=1)
                        throw failure;
                }
                for (const auto &badge:publications(db,id))
                    for (const auto &a:badge.toMap()["attachments"].toList())
                        removedAssets.append(a.toMap()["asset"].toString());
                run(db,"DELETE FROM notices WHERE badge_user=?",{id});
                for (const auto &file:rows(db,"SELECT DISTINCT sha256 FROM files WHERE owner=? AND sha256 IS NOT NULL",{id})) {
                    const auto hash=file.toMap()["sha256"].toString();
                    hashes.append(hash);
                    run(db,"INSERT INTO blob_cleanup(sha256,due_ms) VALUES(?,?) ON CONFLICT(sha256) DO UPDATE SET due_ms=excluded.due_ms",{hash,now});
                }
                run(db,"DELETE FROM admin_uploads WHERE file_id IN (SELECT file_id FROM files WHERE owner=?)",{id});
                run(db,"UPDATE messages SET file_id=NULL,text='Attachment expired' WHERE file_id IN (SELECT file_id FROM files WHERE owner=?)",{id});
                run(db,"DELETE FROM files WHERE owner=?",{id});
                run(db,"UPDATE meetings SET host=NULL WHERE host=?",{id});
                // Leave occupied rooms in the existing "owner stepping down" flow.
                // The detached owner is a non-login placeholder shared across expired
                // accounts. It never inherits membership or access to the messages.
                if (value(db,"SELECT 1 FROM chat_spaces s JOIN conversation_members m ON m.conversation_id=s.conversation_id "
                             "WHERE s.owner_id=? AND m.user_id<>? LIMIT 1",{id,id}).toBool()) {
                    auto placeholder=value(db,"SELECT id FROM users WHERE service='vacant' LIMIT 1");
                    if (!placeholder.isValid()) {
                        run(db,"INSERT INTO users(username,display_name,password_hash,salt,created_ms,approved,service,restricted_until) "
                               "VALUES(?,'Former owner',?,?,?,0,'vacant',-1)",
                            {"vacant_"+QUuid::createUuid().toString(QUuid::Id128),QByteArray("disabled"),QByteArray("disabled"),now});
                        placeholder=value(db,"SELECT id FROM users WHERE service='vacant' LIMIT 1");
                    }
                    run(db,"UPDATE chat_spaces SET owner_id=?,departing=1 WHERE owner_id=? AND EXISTS "
                           "(SELECT 1 FROM conversation_members m WHERE m.conversation_id=chat_spaces.conversation_id AND m.user_id<>?)",
                           {placeholder,id,id});
                }
                const auto rooms=rows(db,"SELECT conversation_id AS room FROM chat_spaces WHERE owner_id=? UNION "
                    "SELECT c.id FROM conversations c JOIN conversation_members m ON m.conversation_id=c.id WHERE c.kind=? AND m.user_id=?",
                    {id,int(ConversationRecord::Kind::Direct),id});
                for (const auto &room:rooms) {
                    const auto key=room.toMap()["room"];
                    run(db,"DELETE FROM reactions WHERE message_id IN (SELECT id FROM messages WHERE conversation_id=?)",{key});
                    for (const auto table:{"chat_reads","audit_deleted","audit_rooms"})
                        run(db,QString("DELETE FROM %1 WHERE conversation_id=?").arg(table),{key});
                    run(db,"DELETE FROM conversations WHERE id=?",{key});
                }
                run(db,"DELETE FROM reactions WHERE user_id=? OR message_id IN (SELECT id FROM messages WHERE from_user=? OR recipient=?)",{id,id,id});
                run(db,"DELETE FROM messages WHERE from_user=? OR recipient=?",{id,id});
                run(db,"DELETE FROM audit_deleted WHERE author_id=?",{id});
                run(db,"DELETE FROM collections WHERE owner_id=?",{id});
                run(db,"DELETE FROM blocked_peers WHERE user_id=? OR peer=?",{id,id});
                run(db,"DELETE FROM gift_receipts WHERE owner_id=? OR sender_id=?",{id,id});
                run(db,"DELETE FROM inventory WHERE seller=?",{id});
                for (const auto table:{"chat_reads","chat_writers","chat_applications","cleared_chats"})
                    run(db,QString("DELETE FROM %1 WHERE user_id=?").arg(table),{id});
                for (const auto table:{"collection_members","wallets","monthly_usage","credit_log","purchase_keys"})
                    run(db,QString("DELETE FROM %1 WHERE uid=?").arg(table),{id});
                run(db,"DELETE FROM users WHERE id=? AND service=''",{id});
                expired.append(id);
            }
            result.state={{"expired",expired},{"hashes",hashes}};
            result.broadcast=!expired.isEmpty();
        } else if (op=="TICK" && admin) {
            // Claim each paid-through date once, in the transaction that writes the DM.
            for (const auto &entry:rows(db,"SELECT uid,until_ms,renewal,credits FROM wallets WHERE until_ms>? AND until_ms<=? "
                                          "AND reminded_until<>until_ms",{now,now+86400000LL})) {
                const auto w=entry.toMap();
                const auto target=w["uid"].toLongLong();
                if (run(db,"UPDATE wallets SET reminded_until=until_ms WHERE uid=? AND until_ms=? AND reminded_until<>until_ms",
                        {target,w["until_ms"]}).numRowsAffected()!=1) continue;
                const auto agreed=w["renewal"].toLongLong();
                const auto deadline=QDateTime::fromMSecsSinceEpoch(w["until_ms"].toLongLong(),QTimeZone::UTC).toString("dd MMM yyyy, HH:mm");
                QString text=QString("Your Premium period ends on %1 UTC. ").arg(deadline);
                if (!agreed) text+="Auto-renewal is off. You can extend Premium in Wallet.";
                else if (price>agreed) text+=QString("The new price is %1 credits. Review it in Wallet to continue.").arg(price);
                else {
                    text+=QString("Auto-renewal costs %1 credits for 30 days. ").arg(price);
                    if (w["credits"].toLongLong()<price*100) text+="Your balance is too low to renew. ";
                    text+="Manage renewal in Wallet.";
                }
                const auto sender=value(db,"SELECT id FROM users WHERE service='news'").toLongLong();
                if (!sender) throw failure;
                const auto key=QString("%1:%2").arg(qMin(target,sender)).arg(qMax(target,sender));
                const auto room=value(db,"INSERT INTO conversations(kind,direct_key,created_ms) VALUES(?,?,?) "
                    "ON CONFLICT(direct_key) DO UPDATE SET direct_key=excluded.direct_key RETURNING id",
                    {int(ConversationRecord::Kind::Direct),key,now});
                for (auto userId:{sender,target})
                    run(db,"INSERT INTO conversation_members(conversation_id,user_id) VALUES(?,?) ON CONFLICT DO NOTHING",{room,userId});
                auto id=value(db,"INSERT INTO messages(conversation_id,from_user,text,timestamp_ms) VALUES(?,?,?,?) RETURNING id",
                              {room,sender,text,now});
                proto::ChatEvt msg;
                msg.set_message_id(id.toULongLong());
                msg.set_conversation_id(room.toULongLong());
                msg.set_from_user_id(sender);
                msg.set_from_display_name("Admin");
                msg.set_timestamp_ms(now);
                msg.set_text(text.toStdString());
                result.notices.append({UserId(target),msg});
            }
        } else if (admin && !uid && op=="XP_RATES") {
            run(db,"UPDATE plan_price SET xp_hour=?,xp_gb=?,xp_coin=? WHERE id=1",
                {number(r,"xpHour",1,100000),number(r,"xpGB",1,100000),number(r,"xpCoin",1,100000)});
            result.broadcast=true;
        } else if (admin && !uid && op=="NOTICE_ORDER") {
            const auto ids=r.value("ids").toStringList();
            if (ids.size()!=value(db,"SELECT count(*) FROM notices WHERE badge_user=0").toInt()
                || QSet<QString>(ids.begin(),ids.end()).size()!=ids.size()) throw QString("Refresh the notice board.");
            for (int i=0;i<ids.size();++i)
                if (run(db,"UPDATE notices SET position=? WHERE id=? AND badge_user=0",{i+1,ids[i]}).numRowsAffected()!=1)
                    throw QString("The notice board has changed.");
            result.broadcast=true;
        } else if (admin && !uid && (op=="NOTICE_SAVE" || op=="NOTICE_DELETE")) {
            const qint64 owner=r.value("badgeUser").toLongLong();
            if (owner && !value(db,"SELECT 1 FROM users WHERE id=? AND service=''",{owner}).toBool())
                throw QString("Select a member.");
            auto id=r.value("id").toString();
            const bool create=id.isEmpty();
            const auto old=value(db,"SELECT attachments FROM notices WHERE id=? AND badge_user=?",{id,owner});
            if (!create && !old.isValid()) throw QString("This notice no longer exists.");
            for (const auto &attachment:QJsonDocument::fromJson(old.toByteArray()).toVariant().toList())
                removedAssets.append(attachment.toMap()["asset"].toString());
            if (op=="NOTICE_DELETE") {
                if (create) throw QString("Choose a notice.");
                run(db,"DELETE FROM notices WHERE id=?",{id});
            } else {
                const auto title=r.value("title").toString().simplified();
                const auto body=r.value("body",QStringLiteral("")).toString().trimmed();
                if (title.isEmpty() || title.size()>300 || body.size()>5000)
                    throw QString("Use a title of 1–300 characters and up to 5,000 characters of text.");
                if (create && value(db,"SELECT count(*) FROM notices WHERE badge_user=?",{owner}).toInt()>=50)
                    throw QString("Remove an older notice before adding another. The board holds 50 notices.");
                const auto files=r.value("attachments").toList();
                if (files.size()>16) throw QString("Choose up to 16 attachments.");
                for (const auto &attachment:files) {
                    const auto item=attachment.toMap();
                    const auto asset=item["asset"].toString();
                    if (!QRegularExpression("^[a-f0-9-]{36}[.](png|bin)$").match(asset).hasMatch()
                        || item.contains("source") || item["name"].toString().size()>255)
                        throw QString("Invalid attachment.");
                    removedAssets.removeAll(asset);
                }
                const auto data=QJsonDocument::fromVariant(files).toJson(QJsonDocument::Compact);
                if (create) id=QUuid::createUuid().toString(QUuid::WithoutBraces);
                run(db,"INSERT INTO notices(id,title,body,attachments,updated_ms,badge_user) VALUES(?,?,?,?,?,?) "
                       "ON CONFLICT(id) DO UPDATE SET title=excluded.title,body=excluded.body,"
                       "attachments=excluded.attachments,updated_ms=excluded.updated_ms",
                    {id,title,body.isEmpty()?QStringLiteral(""):body,QString::fromUtf8(data),now,owner});
            }
            if (owner) {
                result.state["badgeUser"]=owner;
                result.state["awards"]=publications(db,owner);
            }
            result.broadcast=true;
        } else if (admin && !uid && op=="FEE") {
            run(db,"UPDATE plan_price SET credit_fee=? WHERE id=1",{number(r,"percent",0,99)});
            result.broadcast=true;
        } else if (admin && op=="PLANS") {
            constexpr qint64 maxBytes=9000000000000000LL;
            run(db,"UPDATE plan_price SET price=?,reset_price=?,monthly_bytes=?,net_premium=?,storage_free=?,storage_premium=?,"
                   "pins_free=?,pins_premium=?,badge_free=?,badge_premium=?,frame_premium=?,shared_mode=1 WHERE id=1",
                {number(r,"price",1,maxPrice),number(r,"resetPrice",1,maxPrice),
                 number(r,"bytes",-1,maxBytes),number(r,"premiumBytes",-1,maxBytes),
                 number(r,"storageFree",1,maxBytes),number(r,"storagePremium",1,maxBytes),
                 number(r,"freePins",-1,1000000),number(r,"premiumPins",-1,1000000),
                 number(r,"freeBadge",0,1),number(r,"premiumBadge",0,1),number(r,"premiumFrame",0,1)});
            result.broadcast=true;
        } else if (!admin && op=="COLLECTION") {
            editCollection(db,uid,r.value("collection").toMap());
            result.broadcast=true;
        } else if (!admin && op=="OVERLAY") {
            if (!value(db,"SELECT 1 FROM wallets w JOIN plan_price p ON p.id=1 WHERE w.uid=? AND w.until_ms>? AND p.frame_premium=1",{uid,now}).toBool())
                throw QString("Avatar frames require an active Premium plan.");
            const int preset=int(number(r,"preset",0,12));
            const auto raw=r.value("photo").toByteArray();
            if (preset!=12 && !raw.isEmpty()) throw QString("Choose a custom frame to upload a picture.");
            Map overlay{{"preset",preset}};
            if (preset==12) {
                const auto scale=r.value("scale").toDouble(), x=r.value("x").toDouble(), y=r.value("y").toDouble();
                if (!(scale>=0.5 && scale<=2.5 && qAbs(x)<=0.75 && qAbs(y)<=0.75))
                    throw QString("Invalid frame position.");
                QString src;
                if (raw.isEmpty()) {
                    const auto stored=value(db,"SELECT avatar_custom FROM users WHERE id=?",{uid});
                    src=QJsonDocument::fromJson(stored.toByteArray()).toVariant().toMap().value("image").toString();
                } else {
                    QBuffer input;
                    input.setData(raw);
                    input.open(QIODevice::ReadOnly);
                    QImageReader reader(&input,"PNG");
                    reader.setAutoDetectImageFormat(false);
                    const auto size=reader.size();
                    if (raw.size()>290000 || size.isEmpty() || size.width()>256 || size.height()>256)
                        throw QString("Invalid frame image size.");
                    const auto image=reader.read();
                    QBuffer output;
                    output.open(QIODevice::WriteOnly);
                    if (image.isNull() || !image.save(&output,"PNG") || output.size()>290000)
                        throw QString("Invalid frame image.");
                    src="data:image/png;base64,"+QString::fromLatin1(output.data().toBase64());
                }
                if (src.isEmpty()) throw QString("Choose a frame image first.");
                const Map custom{{"image",src},{"preset",12},{"scale",scale},{"x",x},{"y",y}};
                run(db,"UPDATE users SET avatar_custom=? WHERE id=?",{QString::fromUtf8(QJsonDocument::fromVariant(custom).toJson(QJsonDocument::Compact)),uid});
            }
            run(db,"UPDATE users SET avatar_frame=?,avatar_rev=avatar_rev+1 WHERE id=? AND service=''",
                {QString::fromUtf8(QJsonDocument::fromVariant(overlay).toJson(QJsonDocument::Compact)),uid});
            result.broadcast=true;
        } else if (!admin && op=="AVATAR") {
            const auto picture=profilePicture(r.value("photo").toByteArray().toStdString(),r.value("enabled").toBool());
            if (picture.isNull()) throw QString("Choose a valid profile image.");
            run(db,"UPDATE users SET avatar=?,avatar_rev=avatar_rev+1 WHERE id=? AND service=''",{picture,uid});
            result.broadcast=true;
        } else if (admin && op=="ALLOWANCE") {
            if (r.contains("price"))
                run(db,"UPDATE plan_price SET price=? WHERE id=1",{number(r,"price",1,maxPrice)});
            run(db,"UPDATE plan_price SET monthly_bytes=?,shared_mode=1,reset_price=? WHERE id=1",
                {number(r,"bytes",-1,9000000000000000LL),number(r,"resetPrice",1,maxPrice)});
            if (r.contains("freeMask"))
                run(db,"UPDATE plan_price SET free_mask=? WHERE id=1",{number(r,"freeMask",0,15)});
            result.broadcast=true;
        } else if (admin && op=="TRAFFIC") {
            run(db,"UPDATE plan_price SET free_mask=? WHERE id=1",
                {trafficMask(r.value("countedTraffic").toMap())});
            result.broadcast=true;
        } else if (admin && op=="STORAGE") {
            run(db,"UPDATE plan_price SET storage_free=?,storage_premium=?,grace_hours=?,cleanup_auto=? WHERE id=1",
                {number(r,"storageFree",1,9000000000000000LL),number(r,"storagePremium",1,9000000000000000LL),
                 number(r,"graceHours",1,87600),number(r,"cleanupAuto",0,1)});
            result.broadcast=true;
        } else if (admin && op=="PLAN") {
            const auto newPrice=number(r,"price",1,maxPrice);
            run(db,"UPDATE plan_price SET price=? WHERE id=1",{newPrice});
            if (r.contains("limits")) run(db,"UPDATE plan_price SET shared_mode=0 WHERE id=1");
            for (const auto &rule:r.value("limits").toList()) {
                const auto l=rule.toMap();
                if (run(db,"UPDATE free_limits SET unit=?,cap=? WHERE kind=?",{number(l,"unit",0,1),
                       number(l,"cap",-1,9000000000000000LL),l.value("kind")}).numRowsAffected()!=1) throw failure;
            }
            result.broadcast=true;
        } else if (admin && op=="ISSUE") {
            const auto title=r.value("title").toString().trimmed();
            const auto supply=number(r,"quantity",1,1000000);
            const auto cost=number(r,"price",1,maxPrice);
            if (title.isEmpty() || title.size()>80 || r.value("asset").toString().isEmpty()) throw QString("Enter a title and select media.");
            const auto item=value(db,"INSERT INTO collectibles(title,asset,media,supply,original_price) VALUES(?,?,?,?,?) RETURNING id",
                {title,r.value("asset"),r.value("media"),supply,cost});
            run(db,"INSERT INTO inventory(item,seller,owned,listed,price) VALUES(?,0,?,?,?)",{item,supply,supply,cost});
            result.broadcast=true;
        } else if (admin && (op=="EMOJI" || op=="REMOVE_EMOJI")) {
            const auto key=r.value("pattern").toString().trimmed().toLower();
            static const QRegularExpression valid("^[a-z0-9_+-]{1,32}$");
            if (!valid.match(key).hasMatch()) throw QString("Use 1–32 letters, numbers, +, - or _ for the search pattern.");
            run(db,"DELETE FROM custom_emoji WHERE pattern=?",{key});
            if (op=="EMOJI") {
                const auto glyph=r.value("glyph").toString().trimmed();
                const auto image=r.value("picture").toString();
                if (value(db,"SELECT count(*) FROM custom_emoji").toInt()>=100) throw QString("The custom emoji library is full.");
                if (image.isEmpty() && !supportedEmoji(glyph)) throw QString("Choose an image or paste one emoji from the offline set.");
                run(db,"INSERT INTO custom_emoji(pattern,glyph,picture) VALUES(?,?,?)",
                    {key,image.isEmpty()?glyph:QStringLiteral(""),image.isEmpty()?QStringLiteral(""):image});
            }
            result.broadcast=true;
        } else if (op=="LIST") {
            const auto qty=number(r,"quantity",0,1000000);
            const auto cost=number(r,"price",qty ? 1 : 0,maxPrice);
            if (run(db,"UPDATE inventory SET listed=?,price=? WHERE item=? AND seller=? AND owned>=?",
                    {qty,cost,r.value("item"),uid,qty}).numRowsAffected()!=1) throw QString("Check the number of copies you own.");
            result.broadcast=true;
        } else if (!uid) throw QString("Select a user.");
        else if (admin && op=="CREDIT") {
            const auto amount=hundredths(r);
            changeCredits(uid,amount,"Administrator credit",true);
            notify(uid,QString("Your account received %1 credits.").arg(coinText(amount)),"credit");
        } else if (admin && op=="TAG") {
            const auto tag=r.value("tag").toString().simplified();
            if (tag.size()>24) throw QString("Tags may have up to 24 characters.");
            run(db,"UPDATE wallets SET tag=? WHERE uid=?",{tag.isEmpty()?QStringLiteral(""):tag,uid});
            result.broadcast=true;
            notify(uid,tag.isEmpty()?QString("Your public tag was removed."):QString("Your public tag is now %1.").arg(tag));
        } else if ((admin && op=="RESET") || (!admin && op=="RESET_USAGE")) {
            const auto key=QString::number(cycleStart(db,uid,now));
            if (!admin) {
                const auto expected=number(r,"price",1,maxPrice);
                if (value(db,"SELECT reset_price FROM plan_price WHERE id=1").toLongLong()!=expected)
                    throw QString("The reset price changed. Refresh your account first.");
                const auto request=r.value("key").toString();
                if (request.isEmpty() || request.size()>64 || run(db,"INSERT INTO purchase_keys(uid,request_id) VALUES(?,?) "
                    "ON CONFLICT DO NOTHING",{uid,request}).numRowsAffected()!=1) throw QString("Reset already processed.");
                if (!networkUsage(db,uid,key) || value(db,"SELECT CASE WHEN w.until_ms>? THEN p.net_premium ELSE p.monthly_bytes END "
                    "FROM plan_price p JOIN wallets w ON w.uid=? WHERE p.id=1",{now,uid}).toLongLong()<=0)
                    throw QString("A reset is not needed for this account.");
                changeCredits(uid,-expected,"Network allowance reset");
            }
            run(db,"UPDATE users SET prior_bytes=prior_bytes+? WHERE id=?",{networkUsage(db,uid,key),uid});
            run(db,"DELETE FROM monthly_usage WHERE uid=? AND period=?",{uid,key});
            run(db,"UPDATE wallets SET cycle_start=? WHERE uid=?",{now,uid});
            notify(uid,admin ? QString("Your network allowance was reset by an administrator. A new 30-day period has started.")
                             : QString("Your network allowance was restored for 30 days."));
        } else if (admin && op=="GRANT") {
            const auto days=number(r,"days",0,3650);
            const auto until=value(db,"SELECT until_ms FROM wallets WHERE uid=?",{uid}).toLongLong();
            extend(uid,days ? qMax(until,now)+days*86400000 : 0,0);
        } else if (!admin && op=="BADGE") {
            const auto glyph=r.value("badge").toString().trimmed();
            if (!glyph.isEmpty() && !supportedEmoji(glyph)) throw QString("Choose one emoji.");
            if (!run(db,"UPDATE wallets SET badge=? WHERE uid=? AND (SELECT CASE WHEN wallets.until_ms>? THEN badge_premium ELSE badge_free END FROM plan_price WHERE id=1)=1",{glyph.isEmpty()?QStringLiteral(""):glyph,uid,now}).numRowsAffected())
                throw QString("Your plan does not include a name emoji.");
            result.broadcast=true;
        } else if (!admin && op=="END_PREMIUM") {
            if (value(db,"SELECT until_ms FROM wallets WHERE uid=?",{uid}).toLongLong()<=now)
                throw QString("An active membership is required.");
            extend(uid,0,0);
        } else if (!admin && op=="RENEWAL") {
            const auto enabled=r.value("enabled").toBool();
            if (enabled && r.value("price").toLongLong()!=price) throw QString("Price changed. Review the new price first.");
            if (!run(db,"UPDATE wallets SET renewal=? WHERE uid=? AND until_ms>?",{enabled ? price : 0,uid,now}).numRowsAffected())
                throw QString("An active membership is required.");
            notify(uid,enabled ? QString("Automatic renewal enabled at up to %1 credits every 30 days.").arg(price) : "Automatic renewal disabled.");
        } else if (!admin && (op=="GIFT" || op=="SEND_CREDITS" || op=="GIFT_PROFILE")) {
            const auto target=number(r,"recipient",1,9000000000000000LL);
            if (target==uid || !value(db,"SELECT 1 FROM users WHERE id=? AND approved=1 AND service=''",{target}).isValid()
                || value(db,"SELECT 1 FROM blocked_peers WHERE (user_id=? AND peer=?) OR (user_id=? AND peer=?)",
                         {uid,target,target,uid}).isValid()) throw QString("This contact is unavailable.");
            if (op=="GIFT_PROFILE") {
                result.state["items"]=rows(db,"SELECT c.id,c.title,c.asset,c.media,i.owned FROM inventory i "
                    "JOIN collectibles c ON c.id=i.item WHERE i.seller=? AND i.owned>0 ORDER BY c.id DESC",{target});
                result.state["receipts"]=receipts(db,target);
                result.state["awards"]=publications(db,target);
                result.state["level"]=level(db,target);
            } else {
                const auto key=r.value("key").toString();
                if (key.isEmpty() || key.size()>64 || run(db,"INSERT INTO purchase_keys(uid,request_id) VALUES(?,?) "
                    "ON CONFLICT DO NOTHING",{uid,key}).numRowsAffected()!=1) throw QString("Transfer already processed.");
                const auto sender=value(db,"SELECT display_name FROM users WHERE id=?",{uid}).toString();
                const auto recipient=value(db,"SELECT display_name FROM users WHERE id=?",{target}).toString();
                QString description;
                if (op=="SEND_CREDITS") {
                    const auto amount=hundredths(r);
                    const auto percent=value(db,"SELECT credit_fee FROM plan_price WHERE id=1").toLongLong();
                    if (r.contains("expectedFee") && r["expectedFee"].toLongLong()!=percent)
                        throw QString("Transfer fee changed. Check the updated amount before sending.");
                    const auto fee=(amount*percent+50)/100;
                    if (fee>=amount) throw QString("Increase the amount so at least 0.01 credit is received.");
                    ensureWallet(db,target);
                    changeCredits(uid,-(amount-fee),"Sent to "+recipient,true);
                    if (fee) changeCredits(uid,-fee,"Transfer fee",true);
                    changeCredits(target,amount-fee,"Received from "+sender,true);
                    description=QString("%1 credits").arg(coinText(amount-fee));
                } else {
                    const auto item=number(r,"item",1,9000000000000000LL);
                    const auto qty=number(r,"quantity",1,1000000);
                    if (run(db,"UPDATE inventory SET owned=owned-? WHERE seller=? AND item=? AND owned-listed>=?",
                            {qty,uid,item,qty}).numRowsAffected()!=1) throw QString("Only unlisted copies can be sent.");
                    trimReceipts(db,uid,item);
                    run(db,"INSERT INTO inventory(item,seller,owned,listed,price) VALUES(?,?,?,0,0) ON CONFLICT(item,seller) "
                           "DO UPDATE SET owned=inventory.owned+excluded.owned",{item,target,qty});
                    run(db,"INSERT INTO gift_receipts(owner_id,sender_id,item,quantity,received_ms) VALUES(?,?,?,?,?)",
                        {target,uid,item,qty,now});
                    description=QString("%1 × %2").arg(qty).arg(value(db,"SELECT title FROM collectibles WHERE id=?",{item}).toString());
                }
                const auto kind=op=="GIFT" ? QStringLiteral("gift") : QStringLiteral("credit");
                notify(target,QString("%1 sent you %2.").arg(sender,description),kind);
                notify(uid,QString("You sent %1 to %2.").arg(description,recipient),kind);
            }
        } else if (!admin && (op=="BUY" || op=="BUY_PREMIUM")) {
            const auto key=r.value("key").toString();
            if (key.isEmpty() || key.size()>64 ||
                run(db,"INSERT INTO purchase_keys(uid,request_id) VALUES(?,?) ON CONFLICT DO NOTHING",{uid,key}).numRowsAffected()!=1)
                throw QString("This purchase has already been processed.");
            const auto cost=number(r,"price",1,maxPrice);
            if (op=="BUY_PREMIUM") {
                if (cost!=price) throw QString("The price changed. Review the new price first.");
                const qint64 periods=r.value("quantity").toLongLong()==0 ? 1 : number(r,"quantity",1,120);
                const auto wallet=rows(db,"SELECT until_ms,renewal FROM wallets WHERE uid=?",{uid}).first().toMap();
                const auto paidThrough=wallet["until_ms"].toLongLong();
                const auto renewal=paidThrough>now ? wallet["renewal"].toLongLong() : (r.value("enabled").toBool()?price:0LL);
                changeCredits(uid,-price*periods,QString("Premium · %1 days").arg(periods*30));
                extend(uid,qMax(now,paidThrough)+month*periods,renewal);
            } else {
                const auto qty=number(r,"quantity",1,1000000);
                const auto seller=number(r,"seller",0,9000000000000000LL);
                const auto item=number(r,"item",1,9000000000000000LL);
                if (seller==uid || run(db,"UPDATE inventory SET owned=owned-?,listed=listed-? WHERE item=? AND seller=? AND price=? AND listed>=?",
                    {qty,qty,item,seller,cost,qty}).numRowsAffected()!=1) throw QString("This offer changed or sold out. Refresh the market.");
                const auto desc=QString("%1 × %2").arg(qty).arg(value(db,"SELECT title FROM collectibles WHERE id=?",{item}).toString());
                changeCredits(uid,-qty*cost,"Bought "+desc);
                if (seller) {
                    trimReceipts(db,seller,item);
                    changeCredits(seller,qty*cost,"Sold "+desc);
                    notify(seller,QString("Sold %1 for %2 credits.").arg(desc).arg(qty*cost));
                }
                run(db,"INSERT INTO inventory(item,seller,owned,listed,price) VALUES(?,?,?,0,?) ON CONFLICT(item,seller) "
                       "DO UPDATE SET owned=inventory.owned+excluded.owned",{item,uid,qty,cost});
                notify(uid,QString("Bought %1 for %2 credits.").arg(desc).arg(qty*cost));
                result.broadcast=true;
            }
        } else throw QString("Unknown account action.");
        if (op!="TICK" && op!="EXPIRE_INACTIVE" && op!="BULK" && op!="GIFT_PROFILE") result.state.insert(snapshot(db,uid,now));
        if (!removedAssets.isEmpty()) result.state["removedAssets"]=removedAssets;
        if (!db.commit()) throw failure;
    } catch (const QString &error) {
        db.rollback();
        result.error=error;
    }
    return result;
}
} // namespace qm::accounts
