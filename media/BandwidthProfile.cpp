#include "BandwidthProfile.h"

#include <QtGlobal>

namespace qm {

namespace {

struct Anchor
{
    int kbps;
    int width;
    int height;
    int fps;
    int audioBitrate;
};

constexpr Anchor kAnchors[] = {
    {500, 640, 360, 10, 16'000},
    {1200, 854, 480, 15, 24'000},
    {2500, 1280, 720, 24, 32'000},
    {4000, 1280, 720, 30, 48'000},
};

const Anchor &geometryAnchorForKbps(int kbps)
{
    static constexpr Anchor lowBandwidth{200, 426, 240, 8, 16000};
    if (kbps < 400)
        return lowBandwidth;
    if (kbps < 800)
        return kAnchors[0];
    if (kbps < 1800)
        return kAnchors[1];
    if (kbps < 3200)
        return kAnchors[2];
    return kAnchors[3];
}

} // namespace

EncoderConfig BandwidthProfile::videoConfig() const
{
    EncoderConfig vc;
    vc.type = MediaType::Video;
    vc.videoCodec = VideoCodec::H264;
    vc.width = width;
    vc.height = height;
    vc.fps = fps;
    vc.gopFrames = gopFrames;
    vc.bitrate = videoBitrate;
    vc.hwPolicy = HwPolicy::Auto;
    vc.lowLatency = true;
    return vc;
}

EncoderConfig BandwidthProfile::audioConfig() const
{
    EncoderConfig ac;
    ac.type = MediaType::Audio;
    ac.audioCodec = AudioCodec::Opus;
    ac.sampleRate = audioSampleRate;
    ac.channels = audioChannels;
    ac.bitrate = audioBitrate;
    return ac;
}

bool BandwidthProfile::sameGeometry(const BandwidthProfile &other) const
{
    return width == other.width && height == other.height && fps == other.fps;
}

int BandwidthProfile::clampTier(int tier)
{
    return qBound(0, tier, 3);
}

BandwidthProfile BandwidthProfile::fromTier(int tier)
{
    return fromVideoBitrateKbps(kAnchors[clampTier(tier)].kbps);
}

void BandwidthProfile::preserveDetail(int sourceWidth,int sourceHeight,int availableKbps)
{
    if (sourceWidth<2 || sourceHeight<2) return;
    // H.264 4:2:0 requires even dimensions. Reserve about 0.2 bits per
    // pixel per update and sacrifice motion before shrinking UI text.
    width=sourceWidth & ~1;
    height=sourceHeight & ~1;
    fps=qBound(1,int(qint64(availableKbps)*5000/(qint64(width)*height)),12);
    gopFrames=qMax(4,fps*2);
}

BandwidthProfile BandwidthProfile::fromVideoBitrateKbps(int kbps, bool screen, ScreenMode mode)
{
    BandwidthProfile p;
    p.audioSampleRate = 48000;
    p.audioChannels = 1;

    if (kbps <= 0)
        kbps = 1200;
    kbps = qBound(200, kbps, 8000);

    // Continuous bitrate from the slider…
    p.videoBitrate = kbps * 1000;

    // …but stable WxH/fps steps so dragging does not thrash the encoder.
    const Anchor &geo = geometryAnchorForKbps(kbps);
    p.width = geo.width;
    p.height = geo.height;
    p.fps = geo.fps;
    // Trade motion for the extra pixels needed to read small desktop text.
    if (screen && mode == ScreenMode::Quality) {
        // Startup and codec fallback until actual capture dimensions are available.
        if (kbps >= 1900) {
            p.width = 1920; p.height = 1080;
        } else if (kbps >= 1000) {
            p.width = 1280; p.height = 720;
        } else if (kbps >= 700) {
            p.width = 854; p.height = 480;
        }
        p.fps = kbps >= 3200 ? 12 : kbps >= 1800 ? 9 : kbps >= 800 ? 7 : 5;
    } else if (screen && mode == ScreenMode::Responsive) {
        // Prefer recent frames for interactive work and scrolling.
        p.fps = kbps >= 3200 ? 30 : kbps >= 1800 ? 24 : kbps >= 800 ? 20 : kbps >= 400 ? 15 : 10;
    } else if (screen && kbps >= 1100) {
        const bool fullHd = kbps >= 2400;
        p.width = fullHd ? 1920 : 1280;
        p.height = fullHd ? 1080 : 720;
        p.fps = kbps >= 3200 ? 15 : fullHd ? 12 : 10;
    }
    p.gopFrames = qMax(10, p.fps * 2);

    // Keep Opus running through minor video changes within a tier.
    p.audioBitrate = geo.audioBitrate;
    p.tier = kbps >= 3200 ? 3 : kbps >= 1800 ? 2 : kbps >= 800 ? 1 : 0;

    return p;
}

} // namespace qm
