#include "ActivityHistory.h"
#include <QDir>
#include <QMap>
#include <QDebug>

namespace qm {

ActivityHistory::ActivityHistory(const QString &dataDir)
    : m_store(QDir(dataDir).filePath("activity.ini"),QSettings::IniFormat)
{
    // Retain hourly counters for annual and all-time reports.
}

void ActivityHistory::roll()
{
    const auto now=QDateTime::currentDateTime();
    const auto hour=now.toString("yyyyMMddHH");
    if (hour!=m_hour) {
        flush();
        m_hour=hour;
    }
}

void ActivityHistory::request(const QString &user)
{
    roll();
    ++m_pending;
    if (!user.isEmpty()) ++m_users[user];
}

void ActivityHistory::traffic(qint64 bytes,bool failed,const QString &category)
{
    roll();
    m_bytes+=qMax<qint64>(0,bytes);
    if (failed) {
        ++m_errors;
        const QString key=category.isEmpty() ? QStringLiteral("Unclassified") : category;
        if (++m_categories[key]==1) qWarning().noquote()<<"Request failed:"<<key;
    }
}

void ActivityHistory::flush()
{
    if (!m_pending && !m_bytes && !m_errors) return;
    auto add=[this](const QString &field,qint64 n) {
        if (!n) return;
        const auto key=m_hour+"/"+field;
        m_store.setValue(key,m_store.value(key).toLongLong()+n);
    };
    add("requests",m_pending);
    add("errors",m_errors);
    add("bytes",m_bytes);
    for (auto i=m_users.cbegin();i!=m_users.cend();++i)
        add("user_"+QString::fromLatin1(i.key().toUtf8().toHex()),i.value());
    for (auto i=m_categories.cbegin();i!=m_categories.cend();++i) add("failure_"+i.key(),i.value());
    m_categories.clear();
    m_users.clear();
    m_pending=m_bytes=m_errors=0;
    m_store.sync();
    if (m_store.status()!=QSettings::NoError) qWarning("Cannot persist server activity");
}

void ActivityHistory::observeActive(int count)
{
    if (count<=0) return;
    const auto key=QDateTime::currentDateTime().toString("yyyyMMddHH")+"/active";
    if (m_store.value(key).toInt()<count) m_store.setValue(key,count);
}

void ActivityHistory::unexpectedExit()
{
    const auto key=QDateTime::currentDateTime().toString("yyyyMMddHH")+"/exits";
    m_store.setValue(key,m_store.value(key).toLongLong()+1);
    m_store.sync();
}

QVariantMap ActivityHistory::report(int days,const QDateTime &now)
{
    flush();
    QVariantList rows;
    qint64 requests=0, exits=0, peak=0, peakExits=0;
    const bool hourly=days==1, monthly=days==365 || days==0;
    const auto today=now.date();
    QDate first=hourly ? today : days==7 ? today.addDays(-6) :
        days==365 ? today.addDays(-364) : today.addDays(-29);
    if (!days) first=today;
    QMap<QDate,QPair<qint64,qint64>> counts;
    QMap<QDate,int> active;
    int peakActive=0;
    QVariantMap reasons;
    QHash<QString,qint64> ranking;
    QHash<QDate,qint64> bytes,failures;
    qint64 totalBytes=0,totalErrors=0;
    // Iterate only occupied hours, even for installations spanning years.
    for (const auto &key:m_store.childGroups()) {
        if (key.length()!=10) continue;
        const QDate date=QDate::fromString(key.left(8),"yyyyMMdd");
        if (!date.isValid() || date>today || (days && date<first)) continue;
        if (!days && date<first) first=date;
        m_store.beginGroup(key);
        for (const auto &field:m_store.childKeys()) if (field.startsWith("user_"))
            ranking[field.mid(5)]+=m_store.value(field).toLongLong();
        for (const auto &field:m_store.childKeys()) if (field.startsWith("failure_")) {
            const auto label=field.mid(8);
            reasons[label]=reasons[label].toLongLong()+m_store.value(field).toLongLong();
        }
        m_store.endGroup();
        if (hourly) continue;
        const auto bucket=monthly ? QDate(date.year(),date.month(),1) : date;
        bytes[bucket]+=m_store.value(key+"/bytes").toLongLong();
        failures[bucket]+=m_store.value(key+"/errors").toLongLong();
        auto &pair=counts[bucket];
        pair.first+=m_store.value(key+"/requests").toLongLong();
        pair.second+=m_store.value(key+"/exits").toLongLong();
        active[bucket]=qMax(active.value(bucket),m_store.value(key+"/active").toInt());
    }
    const auto start=monthly ? QDate(first.year(),first.month(),1) : first;
    const int buckets=hourly ? 24 : monthly ? (today.year()-start.year())*12+today.month()-start.month()+1
                                         : int(start.daysTo(today))+1;
    for (int i=0;i<buckets;++i) {
        const auto date=monthly ? start.addMonths(i) : hourly ? today : start.addDays(i);
        const auto key=today.toString("yyyyMMdd")+QString::number(i).rightJustified(2,'0');
        const auto n=hourly ? m_store.value(key+"/requests").toLongLong() : counts.value(date).first;
        const auto errors=hourly ? m_store.value(key+"/exits").toLongLong() : counts.value(date).second;
        const auto users=hourly ? m_store.value(key+"/active").toInt() : active.value(date);
        peakActive=qMax(peakActive,users);
        requests+=n;
        exits+=errors;
        peak=qMax(peak,n);
        peakExits=qMax(peakExits,errors);
        const auto label=hourly ? QTime(i,0).toString("HH:mm") : date.toString(monthly ? "MMM yy" : "MMM d");
        const auto traffic=hourly ? m_store.value(key+"/bytes").toLongLong() : bytes.value(date);
        const auto failed=hourly ? m_store.value(key+"/errors").toLongLong() : failures.value(date);
        totalBytes+=traffic;
        totalErrors+=failed;
        const QString period=hourly ? key : date.toString(monthly ? "yyyyMM" : "yyyyMMdd");
        rows.append(QVariantMap{{"period",period},{"label",label},{"requests",n},{"exits",errors},{"active",users},
            {"bytes",traffic},{"errorPercent",n ? qMin(100.,failed*100./n) : 0.}});
    }
    qint64 top=0;
    QString name;
    for (auto it=ranking.cbegin();it!=ranking.cend();++it) if (it.value()>top) {
        top=it.value();
        name=QString::fromUtf8(QByteArray::fromHex(it.key().toLatin1()));
    }
    return {{"reasons",reasons},{"top",name},{"topRequests",top},{"bytes",totalBytes},{"errors",totalErrors},
            {"errorPercent",requests ? qMin(100.,totalErrors*100./requests) : 0.},
            {"rows",rows},{"requests",requests},{"exits",exits},{"peak",peak},{"peakExits",peakExits},{"active",peakActive}};
}

} // namespace qm
