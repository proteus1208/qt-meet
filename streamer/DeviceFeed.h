#pragma once

#include "media/MediaTypes.h"
#include "media/BandwidthProfile.h"
#include <QCapturableWindow>
#include <QSize>
#include "rtc/AdaptiveBitrate.h"
#include <QElapsedTimer>
#include <QObject>
#include <memory>

namespace qm {
class CaptureSource;
class Encoder;
class VideoSender;

// One capture and codec pipeline per active source, independent of viewer count.
class DeviceFeed final : public QObject
{
    Q_OBJECT
public:
    DeviceFeed();
    ~DeviceFeed() override;
    bool start(const SourceSpec &camera,const SourceSpec &mic,int limit,int priority=0,const QCapturableWindow &window={});
    void feedback(const proto::ReceptionReport &report);
    void update(int limit,bool highLoad,bool congested);
    void requestKeyFrame();
    int target() const;

Q_SIGNALS:
    void packet(proto::StationPush::Kind kind,const QByteArray &data,quint32 time);
    void failed(const QString &message);

private:
    void preview(const FrameRef &frame);
    std::unique_ptr<CaptureSource> m_capture;
    std::unique_ptr<Encoder> m_audio;
    std::unique_ptr<VideoSender> m_video;
    AdaptiveBitrate m_rate;
    QElapsedTimer m_preview;
    bool m_busy=false;
    int m_target=0;
    BandwidthProfile profile() const;
    bool m_screen=false;
    BandwidthProfile::ScreenMode m_mode=BandwidthProfile::ScreenMode::Balanced;
    QSize m_candidate,m_pixels;
    int m_samples=0;
};
}
