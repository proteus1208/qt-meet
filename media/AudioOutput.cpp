#include "AudioOutput.h"

#include <QAudioFormat>
#include <QAudioSink>
#include <QMediaDevices>

#include "common/Logger.h"

namespace qm {

AudioOutput::AudioOutput(QObject *parent)
    : QObject(parent)
{
}

AudioOutput::~AudioOutput()
{
    close();
}

bool AudioOutput::open(int sampleRate, int channels, const QAudioDevice &device)
{
    close();
    m_sampleRate = sampleRate > 0 ? sampleRate : 48000;
    m_channels = channels > 0 ? channels : 2;

    QAudioFormat format;
    format.setSampleRate(m_sampleRate);
    format.setChannelCount(m_channels);
    format.setSampleFormat(QAudioFormat::Int16);

    QAudioDevice dev = device;
    if (dev.isNull())
        dev = QMediaDevices::defaultAudioOutput();
    if (dev.isNull())
        return false;
    // Most laptop/HDMI endpoints use stereo. Prefer it over mono even
    // when the driver advertises accepting a single-channel stream.
    if (dev.preferredFormat().channelCount()>=2 && m_channels==1) {
        auto stereo=format;
        stereo.setChannelCount(2);
        if (dev.isFormatSupported(stereo)) format=stereo;
    }
    if (!dev.isFormatSupported(format)) {
        format=dev.preferredFormat();
        format.setSampleFormat(QAudioFormat::Int16);
        if (!dev.isFormatSupported(format)) {
            format=dev.preferredFormat();
            if (format.sampleFormat()!=QAudioFormat::Float) return false;
        }
    }
    m_sampleRate=format.sampleRate();
    m_channels=format.channelCount();

    // Do not parent the sink to this QObject: MediaPlayer may call open() from a
    // worker thread while AudioOutput still has GUI-thread affinity.
    m_sink = new QAudioSink(dev, format);
    qCInfo(lcMedia)<<"Audio output"<<dev.description()<<format;
    m_io = m_sink->start();
    if (!m_io) {
        qCWarning(lcMedia) << "AudioOutput failed to start";
        close();
        return false;
    }
    return true;
}

void AudioOutput::close()
{
    if (m_sink) {
        m_sink->stop();
        delete m_sink;
        m_sink = nullptr;
    }
    m_io = nullptr;
}

qint64 AudioOutput::write(const QByteArray &pcm)
{
    if (!m_io || pcm.isEmpty())
        return 0;
    if (m_sink->format().sampleFormat()!=QAudioFormat::Float) return m_io->write(pcm);
    const auto *source=reinterpret_cast<const qint16 *>(pcm.constData());
    QVector<float> converted(pcm.size()/2);
    for (qsizetype i=0;i<converted.size();++i) converted[i]=source[i]/32768.f;
    const auto written=m_io->write(reinterpret_cast<const char *>(converted.data()),converted.size()*4);
    return written<0 ? written : written/2;
}

qint64 AudioOutput::bufferedUs() const
{
    if (!m_sink)
        return 0;
    const qint64 bytes = m_sink->bufferSize() - m_sink->bytesFree();
    const qint64 bytesPerSec = qint64(m_sampleRate) * m_sink->format().bytesPerFrame();
    if (bytesPerSec <= 0)
        return 0;
    return bytes * 1'000'000 / bytesPerSec;
}

qint64 AudioOutput::freeBytes() const
{
    return m_sink ? qMax<qint64>(0,m_sink->bytesFree())*2/m_sink->format().bytesPerSample() : 0;
}

void AudioOutput::setVolume(qreal volume)
{
    if (m_sink)
        m_sink->setVolume(qBound(0.0, volume, 1.0));
}

qreal AudioOutput::volume() const
{
    return m_sink ? m_sink->volume() : 1.0;
}

void AudioOutput::suspend()
{
    if (m_sink)
        m_sink->suspend();
}

void AudioOutput::resume()
{
    if (m_sink)
        m_sink->resume();
}

} // namespace qm
