#include "RtpPacketizer.h"

#include "common/Logger.h"

#if __has_include(<rtc/rtc.hpp>)
#include <rtc/rtc.hpp>
#define QM_HAVE_DATACHANNEL 1
#endif

namespace qm {

std::shared_ptr<rtc::MediaHandler> RtpPacketizer::createChain(RtpCodec codec,
                                                              quint32 ssrc,
                                                              const QString &cname,
                                                              int mtu)
{
#ifdef QM_HAVE_DATACHANNEL
    using namespace rtc;
    const int pt = payloadType(codec);
    const uint32_t clock = clockRate(codec);
    auto rtpConfig = std::make_shared<RtpPacketizationConfig>(ssrc, cname.toStdString(), pt, clock);
    // Newer libdatachannel: max fragment size is a H264RtpPacketizer ctor arg (not on config).
    const size_t maxFragment = mtu > 200 ? size_t(mtu - 100) : size_t(1000);

    if (codec == RtpCodec::H264) {
        auto packetizer = std::make_shared<H264RtpPacketizer>(NalUnit::Separator::StartSequence,
                                                              rtpConfig, maxFragment);
        auto sr = std::make_shared<RtcpSrReporter>(rtpConfig);
        packetizer->addToChain(sr);
        auto nack = std::make_shared<RtcpNackResponder>();
        packetizer->addToChain(nack);
        return packetizer;
    }

    auto packetizer = std::make_shared<OpusRtpPacketizer>(rtpConfig);
    auto sr = std::make_shared<RtcpSrReporter>(rtpConfig);
    packetizer->addToChain(sr);
    return packetizer;
#else
    Q_UNUSED(codec)
    Q_UNUSED(ssrc)
    Q_UNUSED(cname)
    Q_UNUSED(mtu)
    qCWarning(lcRtc) << "libdatachannel not available; RTP packetizer chain empty";
    return {};
#endif
}

QList<QByteArray> RtpPacketizer::packetize(const std::shared_ptr<rtc::MediaHandler> &chain,
                                           const QByteArray &frame, quint32 timestamp)
{
    QList<QByteArray> packets;
#ifdef QM_HAVE_DATACHANNEL
    if (!chain || frame.isEmpty()) return packets;
    try {
        const auto *first = reinterpret_cast<const std::byte *>(frame.constData());
        rtc::message_vector messages{rtc::make_message(first,first+frame.size(),
                                                      std::make_shared<rtc::FrameInfo>(timestamp))};
        // The first handler is the H.264 packetizer. Each WebRTC send track
        // already keeps its own NACK cache for the resulting RTP packets.
        chain->outgoing(messages,[](rtc::message_ptr) {});
        for (const auto &m : messages)
            packets.append(QByteArray(reinterpret_cast<const char *>(m->data()),int(m->size())));
    } catch (const std::exception &e) {
        qCWarning(lcRtc) << "RTP packetization failed" << e.what();
        packets.clear();
    }
#else
    Q_UNUSED(chain)
    Q_UNUSED(frame)
    Q_UNUSED(timestamp)
#endif
    return packets;
}

quint32 RtpPacketizer::clockRate(RtpCodec codec)
{
    return codec == RtpCodec::H264 ? VideoClockRate : AudioClockRate;
}

int RtpPacketizer::payloadType(RtpCodec codec)
{
    return codec == RtpCodec::H264 ? H264PayloadType : OpusPayloadType;
}

} // namespace qm
