#pragma once

#include <QDateTime>
#include <QSettings>
#include <QHash>
#include <QVariantMap>

namespace qm {

// Calls are serialized on the server event loop. Only aggregate counts are retained.
class ActivityHistory
{
public:
    explicit ActivityHistory(const QString &dataDir);
    ~ActivityHistory() { flush(); }
    void request(const QString &user={});
    void traffic(qint64 bytes,bool failed=false,const QString &category={});
    void observeActive(int count);
    void unexpectedExit();
    void flush();
    QVariantMap report(int days, const QDateTime &now = QDateTime::currentDateTime());
private:
    QSettings m_store;
    QString m_hour;
    void roll();
    qint64 m_pending=0,m_errors=0,m_bytes=0;
    QHash<QString,qint64> m_users,m_categories;
};

} // namespace qm
