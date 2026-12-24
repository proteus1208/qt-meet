#include "ActivityHistory.h"
#include <QDir>
#include <QDebug>

namespace qm {

ActivityHistory::ActivityHistory(const QString &dataDir)
    : m_store(QDir(dataDir).filePath("activity.ini"),QSettings::IniFormat)
{
    const auto oldest=QDate::currentDate().addDays(-31).toString("yyyyMMdd");
    for (const auto &group : m_store.childGroups())
        if (group.size()==10 && group.left(8)<oldest) m_store.remove(group);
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
    const bool hourly=days==1;
    const int buckets=hourly ? 24 : days==7 ? 7 : now.date().addMonths(-1).daysTo(now.date());
    for (int i=0; i<buckets; ++i) {
        const auto date=hourly ? now.date() : now.date().addDays(i+1-buckets);
        const auto day=date.toString("yyyyMMdd");
        qint64 n=0, errors=0;
        for (int h=hourly ? i : 0; h<(hourly ? i+1 : 24); ++h) {
            const auto key=day+QString::number(h).rightJustified(2,'0');
            n+=m_store.value(key+"/requests").toLongLong();
            errors+=m_store.value(key+"/exits").toLongLong();
        }
        requests+=n;
        exits+=errors;
        peak=qMax(peak,n);
        peakExits=qMax(peakExits,errors);
        const auto label=hourly ? QTime(i,0).toString("HH:mm") : date.toString("MMM d");
        rows.append(QVariantMap{{"label",label},{"requests",n},{"exits",errors}});
    }
    return {{"rows",rows},{"requests",requests},{"exits",exits},{"peak",peak},{"peakExits",peakExits}};
}

} // namespace qm
