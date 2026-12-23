#include "HwDetector.h"

#include "BandwidthProfile.h"
#include "Decoder.h"
#include "Encoder.h"
#include "FrameConverter.h"
#include "common/Logger.h"

#include <QElapsedTimer>
#include <QMutex>
#include <QThreadPool>
#include <algorithm>
#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
}

namespace qm {
namespace {
QMutex resultMutex;
CodecPerformance measured;
bool started = false;

// Deterministic, moving luma pattern. Do not touch capture devices or files.
FrameRef pattern(int number, int format)
{
    auto frame = makeFrame();
    if (!frame)
        return {};
    frame->width = 1280;
    frame->height = 720;
    frame->format = format;
    frame->pts = number;
    if (av_frame_get_buffer(frame.get(), 32) < 0)
        return {};
    for (int y = 0; y < frame->height; ++y) {
        auto *row = frame->data[0] + y * frame->linesize[0];
        for (int x = 0; x < frame->width; ++x)
            row[x] = uint8_t(24 + (((x + number * 7) ^ y) % 206));
    }
    for (int i = 1; i < 3 && frame->data[i]; ++i)
        std::memset(frame->data[i], 128, size_t(frame->linesize[i]) * 360);
    return frame;
}

// Require actual, low-delay output. A registered driver, a successful open
// or a codec that produces packets only on drain cannot carry a live call.
int encodeSample(const QString &name, QList<PacketRef> &packets)
{
    Encoder encoder;
    if (!encoder.openNamed(BandwidthProfile::fromTier(2).videoConfig(), name))
        return 0;
    QElapsedTimer timer;
    qint64 elapsed = 0;
    for (int i = 0; i < 30 && packets.size() < 10; ++i) {
        auto frame = pattern(i, encoder.pixelFormat());
        if (!frame)
            return 0;
        timer.start();
        if (encoder.send(frame.get()) != MediaResult::Ok)
            return 0;
        while (auto packet = makePacket()) {
            const auto status = encoder.receive(packet.get());
            if (status == MediaResult::Again)
                break;
            if (status != MediaResult::Ok)
                return 0;
            packets.append(packet);
        }
        elapsed += timer.nsecsElapsed();
        if (elapsed > 1500000000 || i - packets.size() >= 20)
            break;
    }
    if (packets.size() < 4)
        return 0;
    const auto &first = packets.first();
    // The WebRTC packetizer requires an Annex B bitstream.
    if (first->size < 5 || first->data[0] || first->data[1]
        || !(first->data[2] == 1 || (!first->data[2] && first->data[3] == 1)))
        return 0;
    return qMax(1, int(elapsed / packets.size() / 1000));
}

int decodeSample(HwDevice device, const QList<PacketRef> &packets)
{
    Decoder decoder;
    if (!decoder.openH264(device) || decoder.device() != device)
        return 0;
    FrameConverter converter;
    auto frame = makeFrame();
    if (!frame)
        return 0;
    qint64 elapsed = 0;
    int count = 0;
    for (const auto &packet : packets) {
        QElapsedTimer timer;
        timer.start();
        if (decoder.send(packet.get()) != MediaResult::Ok)
            return 0;
        while (true) {
            const auto status = decoder.receive(frame.get());
            if (status == MediaResult::Again)
                break;
            if (status != MediaResult::Ok || decoder.device() != device
                || frame->width != 1280 || frame->height != 720
                || !converter.toVideoFrame(frame.get()).isValid())
                return 0;
            ++count;
        }
        // Exclude creation of the decoder's surface pool on the first frame.
        if (count > 1)
            elapsed += timer.nsecsElapsed();
    }
    return count < 4 ? 0 : qMax(1, int(elapsed / (count - 1) / 1000));
}

CodecPerformance benchmark()
{
    CodecPerformance result;
    QList<PacketRef> sample;
    const auto &caps = HwDetector::caps();
    for (const QString &name : caps.h264Encoders) {
        QList<PacketRef> packets;
        const int cost = encodeSample(name, packets);
        if (!cost || !decodeSample(HwDevice::None, packets))
            continue;
        result.encoders.append(name);
        result.encodeUs.insert(name, cost);
        if (sample.isEmpty())
            sample = packets;
    }
    std::stable_sort(result.encoders.begin(), result.encoders.end(),
                     [&result](const QString &a, const QString &b) {
        return result.encodeUs.value(a) < result.encodeUs.value(b);
    });

    if (!sample.isEmpty()) {
        auto devices = caps.decodeDevices;
        devices.prepend(HwDevice::None);
        int best = 0;
        for (const auto device : devices) {
            const int cost = decodeSample(device, sample);
            if (!cost)
                continue;
            result.decodeUs.insert(device, cost);
            qCInfo(lcMedia) << "H.264 decode + display preparation"
                            << (device == HwDevice::None ? QStringLiteral("CPU") : HwDetector::deviceName(device))
                            << cost << "us/frame";
            if (!best || cost < best) {
                result.decoder = device;
                best = cost;
            }
        }
    }
    result.ready = true;
    qCInfo(lcMedia) << "H.264 720p encode us/frame" << result.encodeUs
                    << "selected decoder" << (result.decoder == HwDevice::None
                          ? QStringLiteral("CPU") : HwDetector::deviceName(result.decoder));
    return result;
}
} // namespace

void HwDetector::startBenchmark()
{
    QMutexLocker lock(&resultMutex);
    if (started)
        return;
    started = true;
    QThreadPool::globalInstance()->start([] {
        auto result = benchmark();
        QMutexLocker lock(&resultMutex);
        measured = std::move(result);
    });
}

CodecPerformance HwDetector::performance()
{
    QMutexLocker lock(&resultMutex);
    return measured;
}

QStringList HwDetector::encoderOrder()
{
    const auto perf = performance();
    // Keep a CPU fallback if a GPU becomes unavailable or hits a session limit.
    auto order = perf.encoders;
    if (order.isEmpty())
        return caps().h264Encoders;
    const auto cpu = softwareEncoder(VideoCodec::H264);
    if (!cpu.isEmpty() && !order.contains(cpu))
        order.append(cpu);
    return order;
}

HwDevice HwDetector::decodeChoice()
{
    const auto perf = performance();
    return perf.decodeUs.isEmpty() ? bestDecodeDevice() : perf.decoder;
}

} // namespace qm
