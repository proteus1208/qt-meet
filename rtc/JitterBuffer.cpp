#include "JitterBuffer.h"

#include "RtpUtil.h"

namespace qm {

JitterBuffer::JitterBuffer(quint32 clockRate, int minDelayMs, int maxDelayMs)
    : m_clockRate(clockRate > 0 ? clockRate : 90000)
    , m_minDelayMs(minDelayMs)
    , m_maxDelayMs(maxDelayMs)
{
    m_stats.delayMs = minDelayMs;
}

void JitterBuffer::push(const QByteArray &rtpPacket, qint64 arrivalUs)
{
    RtpInfo info;
    if (!RtpUtil::parse(rtpPacket, info) || info.isRtcp)
        return;

    if (!m_started) {
        m_nextSequence = info.sequence;
        m_started = true;
    }

    // Map the 16-bit wire sequence into the current playout window.
    const qint16 delta = qint16(info.sequence - quint16(m_nextSequence));
    if (delta < 0) {
        ++m_stats.late;
        return;
    }
    const quint32 key = m_nextSequence + quint32(delta);
    if (m_packets.contains(key))
        return;
    m_packets.insert(key, rtpPacket);
    ++m_stats.received;
    m_stats.bytes += rtpPacket.size();
    updateJitter(info.timestamp, arrivalUs);
    m_missing.removeAll(info.sequence);
    for (quint32 seq = m_nextSequence; seq < key && m_missing.size() < 64; ++seq) {
        if (!m_packets.contains(seq) && !m_missing.contains(quint16(seq)))
            m_missing.append(quint16(seq));
    }
}

bool JitterBuffer::pop(QByteArray &rtpPacket, qint64 nowUs)
{
    if (!m_started || m_packets.isEmpty())
        return false;

    auto it = m_packets.find(m_nextSequence);
    if (it == m_packets.end()) {
        if (m_gapSinceUs < 0)
            m_gapSinceUs = nowUs;
        if (m_packets.lastKey() - m_nextSequence >= (m_repairPending ? 128u : 8u)
            || nowUs - m_gapSinceUs >= m_stats.delayMs * 1000LL) {
            m_stats.lost += m_packets.firstKey() - m_nextSequence;
            m_nextSequence = m_packets.firstKey();
            m_missing.clear();
            m_needKeyFrame = true;
            it = m_packets.find(m_nextSequence);
        } else {
            return false;
        }
    }
    if (it == m_packets.end())
        return false;

    m_gapSinceUs = -1;
    if (m_nextSequence >= m_lastReported) m_repairPending = false;
    rtpPacket = it.value();
    m_packets.erase(it);
    ++m_nextSequence;
    return true;
}

QList<quint16> JitterBuffer::takeNackList()
{
    QList<quint16> out;
    for (quint16 seq : std::as_const(m_missing)) {
        const auto key = m_nextSequence + quint16(seq - quint16(m_nextSequence));
        if (key < m_lastReported) continue;
        if (key - m_nextSequence >= 32) break;
        out.append(seq);
        m_lastReported = key + 1;
    }
    if (!out.isEmpty()) m_repairPending = true;
    m_missing.clear();
    return out;
}

bool JitterBuffer::takeKeyFrameRequest()
{
    if (!m_needKeyFrame)
        return false;
    m_needKeyFrame = false;
    return true;
}

void JitterBuffer::reset()
{
    m_packets.clear();
    m_missing.clear();
    m_started = false;
    m_lastReported = 0;
    m_repairPending = false;
    m_nextSequence = 0;
    m_needKeyFrame = false;
    m_stats = m_previous = {};
    m_gapSinceUs = m_lastArrivalUs = -1;
    m_jitterUs = m_growthUs = 0;
    m_stats.delayMs = m_minDelayMs;
}

JitterBuffer::Stats JitterBuffer::stats() const
{
    return m_stats;
}

JitterBuffer::Stats JitterBuffer::takeInterval()
{
    Stats sample = m_stats;
    sample.received -= m_previous.received;
    sample.lost -= m_previous.lost;
    sample.late -= m_previous.late;
    sample.bytes -= m_previous.bytes;
    sample.delayGrowthMs = int(qMax<qint64>(0, m_growthUs) / 1000);
    m_previous = m_stats;
    m_growthUs = 0;
    return sample;
}

void JitterBuffer::updateJitter(quint32 rtpTimestamp, qint64 arrivalUs)
{
    // Compare frame start times. Counting every fragment of a large video
    // frame as a separate timing sample would hide network jitter.
    if (m_lastArrivalUs >= 0) {
        const qint32 ticks = qint32(rtpTimestamp - m_lastTimestamp);
        const qint64 elapsed = arrivalUs - m_lastArrivalUs;
        if (elapsed < 0 || (ticks <= 0 && elapsed < 2000000))
            return;
        const qint64 expected = qint64(ticks) * 1000000 / m_clockRate;
        if (elapsed < 2000000 && expected > 0 && expected < 2000000) {
            const qint64 delta = elapsed - expected;
            m_jitterUs += (qAbs(delta) - m_jitterUs) / 16.0;
            m_growthUs += delta;
        } else {
            // A paused camera or a new RTP clock starts a new baseline.
            m_jitterUs = m_growthUs = 0;
        }
        m_stats.jitterMs = qRound(m_jitterUs / 1000.0);
        m_stats.delayMs = qBound(m_minDelayMs, 3 * m_stats.jitterMs, m_maxDelayMs);
    }
    m_lastArrivalUs = arrivalUs;
    m_lastTimestamp = rtpTimestamp;
}

} // namespace qm
