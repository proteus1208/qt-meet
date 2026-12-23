#include "RtpDepacketizer.h"

#include "RtpUtil.h"

namespace qm {

RtpDepacketizer::RtpDepacketizer(RtpCodec codec)
    : m_codec(codec)
{
}

void RtpDepacketizer::push(const QByteArray &rtpPacket)
{
    RtpInfo info;
    if (!RtpUtil::parse(rtpPacket, info) || info.isRtcp)
        return;
    const int padding = (uchar(rtpPacket.at(0)) & 0x20) ? uchar(rtpPacket.back()) : 0;
    const int length = int(rtpPacket.size()) - info.headerSize - padding;
    if (length <= 0)
        return;
    const QByteArray payload = rtpPacket.mid(info.headerSize, length);
    if (m_codec == RtpCodec::Opus) {
        m_current = payload;
        m_currentTimestamp = info.timestamp;
        m_ready = m_currentKey = true;
        return;
    }

    // An access unit can contain several NALs and each NAL may span many packets.
    if (info.timestamp != m_currentTimestamp) reset();
    if (m_dropTimestamp) return;
    if (!m_current.isEmpty() && info.sequence != m_nextSequence) {
        m_current.clear();
        m_dropTimestamp = true;
        return;
    }
    m_currentTimestamp = info.timestamp;
    m_nextSequence = quint16(info.sequence + 1);
    static const QByteArray prefix = QByteArray::fromHex("00000001");
    const auto appendNal = [&](const char *data, int size) {
        m_current += prefix;
        m_current.append(data, size);
        const int type = uchar(data[0]) & 31;
        m_currentKey |= type == 5;
    };
    const auto *p = reinterpret_cast<const uchar *>(payload.constData());
    const int type = p[0] & 31;
    if (type >= 1 && type <= 23 && !m_fragmented) {
        appendNal(payload.constData(), length);
    } else if (type == 24 && !m_fragmented) {
        for (int offset = 1; offset < length;) {
            if (offset + 2 > length)
                return reset();
            const int size = (int(p[offset]) << 8) | p[offset + 1];
            offset += 2;
            if (!size || offset + size > length)
                return reset();
            appendNal(payload.constData() + offset, size);
            offset += size;
        }
    } else if (type == 28 && length > 2) {
        if (p[1] & 0x80) {
            if (m_fragmented)
                return reset();
            const char header = char((p[0] & 0xe0) | (p[1] & 31));
            appendNal(&header, 1);
            m_fragmented = true;
        }
        if (!m_fragmented)
            return;
        m_current.append(payload.constData() + 2, length - 2);
        if (p[1] & 0x40)
            m_fragmented = false;
    } else {
        return reset();
    }
    if (m_current.size() > 16 * 1024 * 1024 || (info.marker && m_fragmented))
        return reset();
    m_ready = info.marker && !m_current.isEmpty();
}

bool RtpDepacketizer::takeFrame(Frame &out)
{
    if (!m_ready)
        return false;
    out = {m_current, m_currentTimestamp, m_currentKey, true};
    reset();
    return true;
}

void RtpDepacketizer::reset()
{
    m_current.clear();
    m_dropTimestamp = false;
    m_currentTimestamp = 0;
    m_currentKey = false;
    m_fragmented = false;
    m_ready = false;
}

} // namespace qm
