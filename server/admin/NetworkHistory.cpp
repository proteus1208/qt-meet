#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <netioapi.h>
#endif
#include "NetworkHistory.h"
#include <QFile>
#include <QVariantMap>

namespace qm {
void NetworkHistory::poll()
{
    if (!m_elapsed.isValid()) m_elapsed.start();
    Counters current;
#ifdef Q_OS_WIN
    MIB_IF_TABLE2 *table = nullptr;
    if (GetIfTable2(&table) == NO_ERROR) {
        Counters virtualAdapters;
        for (ULONG i = 0; i < table->NumEntries; ++i) {
            const auto &row = table->Table[i];
            if (row.OperStatus != IfOperStatusUp || row.Type == IF_TYPE_SOFTWARE_LOOPBACK
                || row.InterfaceAndOperStatusFlags.FilterInterface) continue;
            auto &dest = row.InterfaceAndOperStatusFlags.HardwareInterface ? current : virtualAdapters;
            dest.insert(row.InterfaceLuid.Value, {row.InOctets,row.OutOctets});
        }
        if (current.isEmpty()) current = virtualAdapters;
        FreeMibTable(table);
    }
#elif defined(Q_OS_LINUX)
    QFile file("/proc/net/dev");
    if (file.open(QIODevice::ReadOnly)) {
        for (auto line : file.readAll().split('\n')) {
            const int i = line.indexOf(':');
            if (i < 0 || line.left(i).trimmed() == "lo") continue;
            const auto fields = line.mid(i+1).simplified().split(' ');
            if (fields.size() >= 9)
                current.insert(qHash(line.left(i)),{fields[0].toULongLong(),fields[8].toULongLong()});
        }
    }
#endif
    record(m_elapsed.elapsed(),current);
}

void NetworkHistory::record(qint64 now, const Counters &current)
{
    const auto elapsed = now - m_time;
    while (!m_history.isEmpty() && (now - m_history.first().toMap()["time"].toLongLong() >= 60000
                                     || m_history.size() >= 60))
        m_history.removeFirst();
    if (m_time >= 0 && elapsed > 0 && elapsed < 60000 && !current.isEmpty()) {
        quint64 down = 0, up = 0;
        for (auto it = current.cbegin(); it != current.cend(); ++it) {
            auto old = m_previous.constFind(it.key());
            if (old == m_previous.cend()) continue;
            if (it->first >= old->first) down += it->first - old->first;
            if (it->second >= old->second) up += it->second - old->second;
        }
        const double mbps = 0.008 / elapsed;
        m_history.append(QVariantMap{{"time",now},{"rx",down*mbps},{"tx",up*mbps}});
    }
    m_previous = current;
    m_time = now;
}
} // namespace qm
