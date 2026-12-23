#include "AdaptiveBitrate.h"

#include <QtGlobal>

namespace qm {

void AdaptiveBitrate::reset(int ceilingKbps)
{
    m_ceiling = m_target = qBound(200, ceilingKbps, 8000);
    m_clean = m_pressure = m_cooldown = m_silent = 0;
    m_deviceLimit = m_receiverLimit = 8000;
    m_limits.clear();
    m_window = m_last = {};
}

void AdaptiveBitrate::setDeviceLimit(int kbps)
{
    m_deviceLimit = qBound(200, kbps, 8000);
}

int AdaptiveBitrate::targetKbps() const
{
    return m_auto ? qMin(m_target, qMin(m_deviceLimit, m_receiverLimit)) : m_target;
}

void AdaptiveBitrate::setCeiling(int kbps)
{
    const int limit = qBound(200, kbps, 8000);
    if (limit == m_ceiling)
        return;
    // Raising the slider while congested should not erase the backoff.
    m_target = m_target == m_ceiling ? limit : qMin(m_target, limit);
    m_ceiling = limit;
    m_clean = 0;
}

void AdaptiveBitrate::setAutomatic(bool enabled)
{
    if (enabled == m_auto)
        return;
    m_auto = enabled;
    m_limits.clear();
    m_receiverLimit = 8000;
    m_target = m_ceiling;
    m_clean = m_pressure = m_cooldown = 0;
    m_window = {};
}

void AdaptiveBitrate::observe(const proto::ReceptionReport &r)
{
    const bool video = r.kind() == proto::MEDIA_VIDEO;
    m_window.keyFrame |= video && r.key_frame();
    const quint64 expected = quint64(r.received()) + r.lost();
    if (expected < 5 && r.lost() < 2)
        return;
    m_window.valid = true;
    m_window.video |= video;
    // All viewers share one encode. Use the worst observed path, applying
    // at most one reduction per window even if all viewers report loss.
    m_window.lossPermille = qMax(m_window.lossPermille, int(1000ULL * r.lost() / expected));
    m_window.jitterMs = qMax(m_window.jitterMs, int(qMin(2000U, r.jitter_ms())));
    m_window.delayGrowthMs = qMax(m_window.delayGrowthMs, int(qMin(2000U, r.delay_growth_ms())));
    if (video && m_auto) {
        // Feedback timers on different clients need not line up. Only a
        // receiver's own clean report can clear its active processing limit.
        // Delayed samples can arrive together. Preserve the most restrictive
        // sample for the whole tick just as we do with packet loss.
        const auto previous = m_limits.value(r.receiver_id());
        const bool sameTick = previous.remaining == 3;
        if (r.decode_limit_kbps()) {
            const int limit = int(qBound(200U, r.decode_limit_kbps(), 8000U));
            m_limits.insert(r.receiver_id(), {sameTick ? qMin(previous.kbps, limit) : limit, 3});
        } else if (!sameTick) {
            m_limits.remove(r.receiver_id());
        }
    }
    if (video && r.received_kbps()) {
        const int kbps = int(qMin(100000U, r.received_kbps()));
        m_window.videoKbps = m_window.videoKbps ? qMin(kbps, m_window.videoKbps) : kbps;
    }
}

void AdaptiveBitrate::tick(bool videoActive)
{
    const Sample sample = m_window;
    m_window = {};
    m_receiverLimit = 8000;
    for (auto it = m_limits.begin(); it != m_limits.end();) {
        m_receiverLimit = qMin(m_receiverLimit, it->kbps);
        if (--it->remaining <= 0)
            it = m_limits.erase(it);
        else
            ++it;
    }
    if (m_cooldown)
        --m_cooldown;
    if (!sample.valid) {
        m_last.keyFrame = sample.keyFrame;
        if (++m_silent >= 3) {
            m_receiverLimit = 8000;
            m_last = sample;
            m_pressure = m_clean = 0;
        }
        return; // An idle stream provides no evidence of spare capacity.
    }
    m_silent = 0;
    m_last = sample;
    if (!m_auto)
        return;

    const bool severe = sample.lossPermille >= 100 || sample.delayGrowthMs >= 180;
    const bool pressure = sample.jitterMs >= 35 || sample.delayGrowthMs >= 60;
    m_pressure = pressure ? m_pressure + 1 : 0;
    if (severe || sample.lossPermille >= 30 || m_pressure >= 2) {
        m_clean = 0;
        if (!m_cooldown) {
            m_target = qMax(200, targetKbps() * (severe ? 55 : 78) / 100);
            m_cooldown = 2;
            m_pressure = 0;
        }
    } else if ((sample.video || !videoActive) && sample.lossPermille < 10 && sample.jitterMs < 20
               && sample.delayGrowthMs < 30) {
        if (++m_clean >= 4) {
            m_target = qMin(m_ceiling, m_target + qMax(100, m_target / 5));
            m_clean = 0;
        }
    } else {
        m_clean = 0;
    }
}

} // namespace qm
