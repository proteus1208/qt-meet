#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QVariantList>

namespace qm {

// Host adapter counters include provider input, file transfers, WebRTC,
// multicast and other applications on the server computer.
class NetworkHistory
{
public:
    using Counters = QHash<quint64, QPair<quint64,quint64>>;
    void poll();
    void record(qint64 now, const Counters &current);
    QVariantList samples() const { return m_history; }
    bool available() const { return !m_previous.isEmpty(); }
private:
    QElapsedTimer m_elapsed;
    qint64 m_time = -1;
    Counters m_previous;
    QVariantList m_history;
};
} // namespace qm
