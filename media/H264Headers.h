#pragma once

#include <QByteArray>

namespace qm {

// QtMeet sends a single H.264 configuration per encoder in Annex B format.
// Some encoders emit SPS/PPS only at startup. Repeat them on later IDRs so
// viewers can join mid-stream without restarting the publisher.
class H264Headers
{
public:
    bool prepare(QByteArray &unit)
    {
        static const QByteArray start = QByteArray::fromHex("000001");
        bool hasSps = false, hasPps = false;
        auto pos = unit.indexOf(start);
        while (pos >= 0 && pos + 3 < unit.size()) {
            const auto nal = pos + 3;
            const int type = uchar(unit.at(nal)) & 31;
            if (type == 5) {
                if (m_sps.isEmpty() || m_pps.isEmpty()) return false;
                if (!hasPps) unit.insert(pos, m_pps);
                if (!hasSps) unit.prepend(m_sps);
                return true;
            }
            if (type >= 1 && type <= 4) break; // Never scan compressed slice data.
            const auto next = unit.indexOf(start, nal + 1);
            if (type == 7 || type == 8) {
                auto end = next < 0 ? unit.size() : next;
                while (end > nal && !unit.at(end - 1)) --end;
                if (end - nal < 2 || end - nal > 65535) return false;
                const auto set = start + unit.mid(nal, end - nal);
                if (type == 7) {
                    if (m_sps != set) m_pps.clear();
                    m_sps = set;
                    hasSps = true;
                } else {
                    m_pps = set;
                    hasPps = true;
                }
            }
            pos = next;
        }
        return false;
    }
private:
    QByteArray m_sps, m_pps;
};

} // namespace qm
