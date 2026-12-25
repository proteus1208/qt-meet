#pragma once

#include <QDateTime>
#include <QSettings>
#include <QVariantMap>

namespace qm {

// Calls are serialized on the server event loop. Only aggregate counts are retained.
class ActivityHistory
{
public:
    explicit ActivityHistory(const QString &dataDir);
    ~ActivityHistory() { flush(); }
    void request();
    void observeActive(int count);
    void unexpectedExit();
    void flush();
    QVariantMap report(int days, const QDateTime &now = QDateTime::currentDateTime());
private:
    QSettings m_store;
    QString m_hour;
    qint64 m_pending = 0;
};

} // namespace qm
