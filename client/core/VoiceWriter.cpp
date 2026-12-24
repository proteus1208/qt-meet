#include "VoiceWriter.h"
extern "C" {
#include <libavformat/avformat.h>
#include <libavutil/frame.h>
#include <libavutil/channel_layout.h>
}

namespace qm {

VoiceWriter::~VoiceWriter() { close(); }

void VoiceWriter::close()
{
    if (m_container) {
        avio_closep(&m_container->pb);
        avformat_free_context(m_container);
        m_container=nullptr;
    }
    m_encoder.close();
}

bool VoiceWriter::open(const QString &path,const QAudioFormat &format)
{
    if (m_container || !format.isValid() || path.isEmpty()) return false;
    m_format=format;
    EncoderConfig config;
    config.type=MediaType::Audio;
    config.bitrate=32000;
    if (!m_encoder.open(config)) return false;
    const auto file=path.toUtf8();
    if (avformat_alloc_output_context2(&m_container,nullptr,"ogg",file.constData())<0) return false;
    auto *stream=avformat_new_stream(m_container,nullptr);
    if (!stream || !m_encoder.fillParameters(stream->codecpar)) return false;
    stream->time_base={1,config.sampleRate};
    return avio_open(&m_container->pb,file.constData(),AVIO_FLAG_WRITE)>=0
           && avformat_write_header(m_container,nullptr)>=0;
}

int VoiceWriter::duration() const
{
    return m_format.sampleRate()>0 ? int(m_frames*1000/m_format.sampleRate()) : 0;
}

bool VoiceWriter::packet(AVPacket *packet)
{
    packet->stream_index=0;
    av_packet_rescale_ts(packet,{1,48000},m_container->streams[0]->time_base);
    if (av_interleaved_write_frame(m_container,packet)<0) return false;
    ++m_packets;
    return true;
}

QVariantList VoiceWriter::waveform() const
{
    // Retain the shape of the whole recording using at most 96 display bars.
    QVariantList bins;
    const int size=int(m_peaks.size()), n=qMin(size,96);
    for (int i=0; i<n; ++i) {
        float peak=0;
        for (int j=i*size/n; j<(i+1)*size/n; ++j) peak=qMax(peak,m_peaks[j]);
        bins.append(peak);
    }
    return bins;
}

bool VoiceWriter::append(const QByteArray &pcm)
{
    if (!m_container) return false;
    m_tail.append(pcm);
    const auto stride=m_format.bytesPerFrame();
    const auto count=qMin<qint64>(m_tail.size()/stride,qint64(m_format.sampleRate())*limitMs/1000-m_frames);
    if (!count) return true;
    auto frame=makeFrame();
    if (!frame) return false;
    switch (m_format.sampleFormat()) {
    case QAudioFormat::UInt8: frame->format=AV_SAMPLE_FMT_U8; break;
    case QAudioFormat::Int16: frame->format=AV_SAMPLE_FMT_S16; break;
    case QAudioFormat::Int32: frame->format=AV_SAMPLE_FMT_S32; break;
    case QAudioFormat::Float: frame->format=AV_SAMPLE_FMT_FLT; break;
    default: return false;
    }
    av_channel_layout_default(&frame->ch_layout,m_format.channelCount());
    frame->sample_rate=m_format.sampleRate();
    frame->nb_samples=int(count);
    if (av_frame_get_buffer(frame.get(),0)<0) return false;
    memcpy(frame->data[0],m_tail.constData(),size_t(count*stride));
    // Sample the actual input before conversion. One peak per 50 ms.
    for (int i=0; i<count; ++i) {
        const int bin=int((m_frames+i)*20/m_format.sampleRate());
        if (bin>=m_peaks.size()) m_peaks.append(0);
        const auto *data=m_tail.constData()+i*stride;
        for (int ch=0; ch<m_format.channelCount(); ++ch) {
            const auto level=qAbs(m_format.normalizedSampleValue(data+ch*m_format.bytesPerSample()));
            m_peaks[bin]=qMax(m_peaks[bin],level);
        }
    }
    m_tail.remove(0,count*stride);
    m_frames+=count;
    for (const auto &encoded : m_encoder.encodeAudio(frame.get()))
        if (!packet(encoded.get())) return false;
    return true;
}

bool VoiceWriter::finish()
{
    if (!m_container || duration()<200 || m_encoder.send(nullptr)!=MediaResult::Ok) return false;
    for (;;) {
        auto encoded=makePacket();
        if (!encoded) return false;
        const auto status=m_encoder.receive(encoded.get());
        if (status==MediaResult::Eof) break;
        if (status!=MediaResult::Ok || !packet(encoded.get())) return false;
    }
    if (!m_packets || av_write_trailer(m_container)<0) return false;
    const bool ok=avio_closep(&m_container->pb)>=0;
    close();
    return ok;
}

} // namespace qm
