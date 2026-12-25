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

void ActivityHistory::request()
{
    const auto now=QDateTime::currentDateTime();
    const auto hour=now.toString("yyyyMMddHH");
    if (hour!=m_hour) {
        flush();
        m_hour=hour;
    }
    ++m_pending;
}

void ActivityHistory::flush()
{
    if (!m_pending) return;
    const auto key=m_hour+"/requests";
    m_store.setValue(key,m_store.value(key).toLongLong()+m_pending);
    m_pending=0;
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
        days==365 ? today.addYears(-1).addDays(1) : today.addMonths(-1).addDays(1);
    if (!days) first=today;
    QMap<QDate,QPair<qint64,qint64>> counts;
    QMap<QDate,int> active;
    int peakActive=0;
    // Iterate only occupied hours, even for installations spanning years.
    for (const auto &key:m_store.childGroups()) {
        if (key.length()!=10) continue;
        const QDate date=QDate::fromString(key.left(8),"yyyyMMdd");
        if (!date.isValid() || date>today || (days && date<first)) continue;
        if (!days && date<first) first=date;
        if (hourly) continue;
        const auto bucket=monthly ? QDate(date.year(),date.month(),1) : date;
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
        rows.append(QVariantMap{{"label",label},{"requests",n},{"exits",errors},{"active",users}});
    }
    return {{"rows",rows},{"requests",requests},{"exits",exits},{"peak",peak},{"peakExits",peakExits},{"active",peakActive}};
}

} // namespace qm
