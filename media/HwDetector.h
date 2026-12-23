#pragma once

#include "MediaTypes.h"

namespace qm {

// The inventory lists drivers/codecs found at runtime. The background
// benchmark separately verifies live H.264 at 720p, including frame transfer.
struct CodecPerformance
{
    bool ready = false;
    QStringList encoders;
    QMap<QString, int> encodeUs;
    QMap<HwDevice, int> decodeUs;
    HwDevice decoder = HwDevice::None;
};

class HwDetector
{
public:
    static const HwCaps &caps();            // cached probe result
    static HwCaps probe();
    static void startBenchmark();
    static CodecPerformance performance();
    static QStringList encoderOrder();
    static HwDevice decodeChoice();

    static HwDevice bestDecodeDevice(HwPolicy policy = HwPolicy::Auto);
    static QString  bestEncoder(VideoCodec codec, HwPolicy policy = HwPolicy::Auto);
    static QString  softwareEncoder(VideoCodec codec);

    static QString  deviceName(HwDevice device);
    static int      toAvDeviceType(HwDevice device);

private:
    static bool hasEncoder(const QString &name);
    static bool tryCreateDevice(HwDevice device);
};

} // namespace qm
