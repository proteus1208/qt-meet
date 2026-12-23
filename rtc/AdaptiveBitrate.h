#pragma once

#include "messages.pb.h"
#include <QHash>

namespace qm {

// One controller per encoder. A timer closes the window once per second,
// regardless of how many meeting participants sent feedback.
class AdaptiveBitrate
{
public:
    struct Sample {
        int lossPermille = 0;
        int jitterMs = 0;
        int delayGrowthMs = 0;
        int videoKbps = 0;
        bool valid = false;
        bool video = false;
        bool keyFrame = false;
    };

    void reset(int ceilingKbps);
    void setCeiling(int kbps);
    void setAutomatic(bool enabled);
    void observe(const proto::ReceptionReport &report);
    void tick(bool videoActive = true);
    bool automatic() const { return m_auto; }
    void setDeviceLimit(int kbps);
    int targetKbps() const;
    bool deviceLimited() const { return targetKbps() < m_target; }
    bool receiverLimited() const { return deviceLimited() && m_receiverLimit <= m_deviceLimit; }
    const Sample &last() const { return m_last; }

private:
    int m_ceiling = 1200;
    int m_target = 1200;
    int m_deviceLimit = 8000;
    int m_receiverLimit = 8000;
    struct ReceiverLimit { int kbps; int remaining; };
    QHash<quint64, ReceiverLimit> m_limits;
    int m_clean = 0;
    int m_pressure = 0;
    int m_cooldown = 0;
    int m_silent = 0;
    bool m_auto = true;
    Sample m_window;
    Sample m_last;
};

} // namespace qm
