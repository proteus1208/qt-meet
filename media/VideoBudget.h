#pragma once

#include <QtGlobal>

namespace qm {

// A processing ceiling independent of the network estimate. Values are
// chosen inside BandwidthProfile's tiers, so a reduction also saves pixels.
class VideoBudget
{
public:
    static constexpr int Unlimited = 8000;
    int limitKbps() const { return m_limit; }
    int averageUs() const { return m_averageUs; }

    void seed(int cost720Us)
    {
        // Reserve headroom for the rest of the call. A live sample can
        // later raise this initial estimate if the machine has capacity.
        if (cost720Us <= 0 || m_seeded)
            return;
        m_seeded = true;
        const int estimate = cost720Us > 180000 ? 350 : cost720Us > 90000 ? 650
                           : cost720Us > 32000 ? 1400 : cost720Us > 26000 ? 2600 : Unlimited;
        m_limit = qMin(m_limit, estimate);
    }

    void record(qint64 workUs)
    {
        m_workUs += qMax<qint64>(1, workUs);
        ++m_frames;
    }

    // Called once per second. Do not count an idle camera as spare capacity.
    bool tick(int height, int fps, bool highLoad)
    {
        const int frames = m_frames;
        m_averageUs = frames ? int(m_workUs / frames) : 0;
        m_frames = 0;
        m_workUs = 0;
        if (frames == 0 || height <= 0) {
            m_slow = m_clean = 0;
            return false;
        }
        const auto utilization = qint64(m_averageUs) * qBound(1, fps, 60);
        const bool slow = utilization >= 850000;
        if (slow || highLoad) {
            m_clean = 0;
            if (++m_slow < 2)
                return false;
            m_slow = 0;
            const int lower = height > 720 ? 1800 : height == 720 && fps <= 15 ? 950
                              : height > 480 ? (fps > 24 && m_limit > 2600 ? 2600 : 1400)
                              : height > 360 ? 650 : 350;
            m_limit = qMin(m_limit, lower);
            return slow;
        }
        m_slow = 0;
        if (utilization >= 400000 || frames < 3) {
            m_clean = 0;
        } else if (++m_clean >= 10) {
            m_clean = 0;
            m_limit = m_limit <= 350 ? 650 : m_limit <= 650 ? 1400
                    : m_limit <= 1400 ? 2600 : Unlimited;
        }
        return false;
    }

private:
    int m_limit = Unlimited;
    int m_averageUs = 0;
    qint64 m_workUs = 0;
    int m_frames = 0;
    int m_slow = 0;
    int m_clean = 0;
    bool m_seeded = false;
};

} // namespace qm
