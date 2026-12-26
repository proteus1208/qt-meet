#include "MediaSource.h"

#include <cstring>

#include <QByteArray>
#include <QThread>
#include <mutex>

#if defined(Q_OS_WIN)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#include <QMediaDevices>
#include <QAudioDevice>
#  include <dshow.h>
#  include <wrl/client.h>
#  include <QScopeGuard>
#endif

extern "C" {
#include <libavdevice/avdevice.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/dict.h>
#include <libavutil/opt.h>
}

#include "common/Logger.h"

namespace qm {

namespace {

#if defined(Q_OS_WIN)
const AVInputFormat *findDemuxer(const char *name)
{
    if (const AVInputFormat *fmt = av_find_input_format(name))
        return fmt;
    void *opaque = nullptr;
    const AVInputFormat *fmt = nullptr;
    while ((fmt = av_demuxer_iterate(&opaque))) {
        if (fmt->name && strcmp(fmt->name, name) == 0)
            return fmt;
    }
    return nullptr;
}

#endif

void ensureFfmpeg()
{
    static std::once_flag init;
    std::call_once(init, [] {
        avformat_network_init();
        // Register the linked libavdevice once. Loading every matching DLL in
        // the executable folder can register devices against the wrong ABI.
        avdevice_register_all();
    });
}

SourceKind kindFromUrl(const QString &location)
{
    if (location.startsWith(QStringLiteral("rtsp://"), Qt::CaseInsensitive))
        return SourceKind::Rtsp;
    if (location.startsWith(QStringLiteral("http://"), Qt::CaseInsensitive)
        || location.startsWith(QStringLiteral("https://"), Qt::CaseInsensitive))
        return SourceKind::Url;
    return SourceKind::File;
}

} // namespace

MediaSource::MediaSource() = default;

MediaSource::~MediaSource()
{
    close();
}

bool MediaSource::open(const SourceSpec &spec)
{
    ensureFfmpeg();
    close();
    m_spec = spec;
    m_interrupt.store(false);
    if (m_timeout && QThread::currentThread()->isInterruptionRequested()) return false;
    if (m_timeout) m_deadline.setRemainingTime(m_timeout);
    m_error.clear();

    AVDictionary *opts = nullptr;
    for (auto it = spec.options.cbegin(); it != spec.options.cend(); ++it)
        av_dict_set(&opts, it.key().toUtf8().constData(), it.value().toUtf8().constData(), 0);

    if (spec.kind == SourceKind::Rtsp || kindFromUrl(spec.location) == SourceKind::Rtsp) {
        av_dict_set(&opts, "rtsp_transport", "tcp", 0);
        av_dict_set(&opts, "stimeout", "5000000", 0);
    }
    if (spec.kind == SourceKind::Url || kindFromUrl(spec.location) == SourceKind::Url)
        av_dict_set(&opts, "reconnect", "1", 0);

    const AVInputFormat *iformat = nullptr;
    if (!spec.format.isEmpty()) {
        const QByteArray fmtName = spec.format.toUtf8();
#if defined(Q_OS_WIN)
        iformat = findDemuxer(fmtName.constData());
#else
        iformat = av_find_input_format(fmtName.constData());
#endif
        if (!iformat) {
            // Prefer DXGI grab when present (FFmpeg 6+), else report missing gdigrab.
            if (spec.kind == SourceKind::Screen && !spec.options.contains("video_size")) {
#if defined(Q_OS_WIN)
                iformat = findDemuxer("ddagrab");
#else
                iformat = av_find_input_format("ddagrab");
#endif
                if (iformat)
                    qCInfo(lcMedia) << "Using ddagrab instead of" << spec.format;
            }
            if (!iformat) {
                m_error = QStringLiteral("FFmpeg input format '%1' not found (is libavdevice/gdigrab "
                                         "in the FFmpeg DLLs next to the exe?)")
                              .arg(spec.format);
                av_dict_free(&opts);
                qCWarning(lcMedia) << "MediaSource open failed:" << m_error << spec.location;
                return false;
            }
        }
    }

    AVFormatContext *fmt = avformat_alloc_context();
    if (!fmt) {
        m_error = QStringLiteral("avformat_alloc_context failed");
        av_dict_free(&opts);
        return false;
    }
    fmt->interrupt_callback.callback = &MediaSource::interruptCallback;
    fmt->interrupt_callback.opaque = this;

    // gdigrab / ddagrab expect the device name as URL ("desktop" / "0").
    QByteArray url = spec.location.toUtf8();
    if (iformat && QString::fromLatin1(iformat->name) == QLatin1String("ddagrab")
        && (url.isEmpty() || url == "desktop"))
        url = QByteArrayLiteral("0");

    int err = avformat_open_input(&fmt, url.constData(), iformat, &opts);
    // Never allow a bounded desktop request to silently open the entire
    // desktop when a capture backend ignores a size or position option.
    if (err >= 0 && spec.kind == SourceKind::Screen && spec.options.contains("video_size")) {
        for (const auto *option : {"offset_x","offset_y","grab_x","grab_y","video_size"}) {
            if (av_dict_get(opts,option,nullptr,0)) {
                m_error = QStringLiteral("The device did not accept the screen selection.");
                av_dict_free(&opts);
                avformat_close_input(&fmt);
                return false;
            }
        }
    }
    av_dict_free(&opts);
    if (err < 0) {
        m_error = errorString(err);
        avformat_free_context(fmt);
        if (err != AVERROR_EXIT || !m_interrupt.load())
            qCWarning(lcMedia) << "MediaSource open failed:" << m_error << spec.format;
        return false;
    }

    // GDI captures run at the requested rate. Probing the rate from desktop
    // frames adds startup latency and can exhaust the probe budget in one frame.
    if (spec.kind == SourceKind::Screen && iformat && !qstrcmp(iformat->name, "gdigrab"))
        fmt->fps_probe_size = 0;
    err = avformat_find_stream_info(fmt, nullptr);
    if (err < 0) {
        m_error = errorString(err);
        avformat_close_input(&fmt);
        return false;
    }

    m_format = fmt;
    qCInfo(lcMedia) << "Opened source" << spec.format << "streams" << m_format->nb_streams;
    return true;
}

void MediaSource::close()
{
    if (!m_format)
        return;
    avformat_close_input(&m_format);
    m_format = nullptr;
}

bool MediaSource::isOpen() const
{
    return m_format != nullptr;
}

bool MediaSource::isLive() const
{
    if (!m_format)
        return false;
    if (m_spec.kind == SourceKind::Camera || m_spec.kind == SourceKind::Microphone
        || m_spec.kind == SourceKind::Rtsp || m_spec.kind == SourceKind::Screen)
        return true;
    return m_format->duration <= 0;
}

MediaResult MediaSource::readPacket(AVPacket *packet)
{
    if (!m_format || !packet)
        return MediaResult::Error;
    if (m_timeout) m_deadline.setRemainingTime(m_timeout);
    av_packet_unref(packet);
    const int err = av_read_frame(m_format, packet);
    if (err == AVERROR_EOF)
        return MediaResult::Eof;
    if (err == AVERROR(EAGAIN))
        return MediaResult::Again;
    if (err < 0) {
        m_error = errorString(err);
        return MediaResult::Error;
    }
    return MediaResult::Ok;
}

bool MediaSource::seek(qint64 positionUs)
{
    if (!m_format || isLive())
        return false;
    const int err = av_seek_frame(m_format, -1, positionUs, AVSEEK_FLAG_BACKWARD);
    if (err < 0) {
        m_error = errorString(err);
        return false;
    }
    return true;
}

void MediaSource::interrupt()
{
    m_interrupt.store(true);
}

QString MediaSource::container() const
{
    return m_format ? QString::fromUtf8(m_format->iformat->name) : QString();
}

int MediaSource::streamPid(int index) const
{
    if (index < 0 || container() != "mpegts" || unsigned(index) >= m_format->nb_streams) return -1;
    return m_format->streams[index]->id;
}

QVariantList MediaSource::programs() const
{
    QVariantList result;
    if (!m_format) return result;
    for (unsigned i = 0; i < m_format->nb_programs; ++i) {
        const auto *p = m_format->programs[i];
        const auto *name = av_dict_get(p->metadata, "service_name", nullptr, 0);
        QVariantList indices;
        for (unsigned j = 0; j < p->nb_stream_indexes; ++j)
            indices.append(int(p->stream_index[j]));
        result.append(QVariantMap{{"id", p->id}, {"name", name ? QString::fromUtf8(name->value) : QString()},
                                  {"indices", indices}});
    }
    return result;
}

QString MediaSource::streamLabel(int index) const
{
    if (!m_format || index < 0 || unsigned(index) >= m_format->nb_streams) return {};
    auto *stream = m_format->streams[index];
    QStringList parts;
    if (streamPid(index) >= 0) parts << QString("PID %1").arg(streamPid(index));
    if (auto *program = av_find_program_from_stream(m_format, nullptr, index)) {
        parts << QString("Program %1").arg(program->id);
        if (auto *name = av_dict_get(program->metadata, "service_name", nullptr, 0))
            parts << QString::fromUtf8(name->value);
    }
    if (auto *lang = av_dict_get(stream->metadata, "language", nullptr, 0))
        parts.prepend(QString::fromUtf8(lang->value));
    return parts.join(" · ");
}

QList<StreamInfo> MediaSource::streams() const
{
    QList<StreamInfo> out;
    if (!m_format)
        return out;
    for (unsigned i = 0; i < m_format->nb_streams; ++i) {
        const AVStream *st = m_format->streams[i];
        if (!st || !st->codecpar)
            continue;
        StreamInfo info;
        info.index = int(i);
        info.timeBaseNum = st->time_base.num;
        info.timeBaseDen = st->time_base.den;
        info.durationUs = (st->duration > 0)
                               ? av_rescale_q(st->duration, st->time_base, {1, AV_TIME_BASE})
                               : m_format->duration;
        const AVCodecParameters *par = st->codecpar;
        if (par->codec_type == AVMEDIA_TYPE_VIDEO) {
            info.type = MediaType::Video;
            info.width = par->width;
            info.height = par->height;
            if (st->avg_frame_rate.den)
                info.fps = av_q2d(st->avg_frame_rate);
        } else if (par->codec_type == AVMEDIA_TYPE_AUDIO) {
            info.type = MediaType::Audio;
            info.sampleRate = par->sample_rate;
#if LIBAVCODEC_VERSION_MAJOR >= 60
            info.channels = par->ch_layout.nb_channels;
#else
            info.channels = par->channels;
#endif
        } else {
            info.type = MediaType::Other;
        }
        if (const AVCodec *codec = avcodec_find_decoder(par->codec_id))
            info.codecName = QString::fromUtf8(codec->name);
        out.append(info);
    }
    return out;
}

int MediaSource::bestStream(MediaType type) const
{
    if (!m_format)
        return -1;
    const AVMediaType avType = (type == MediaType::Video)   ? AVMEDIA_TYPE_VIDEO
                               : (type == MediaType::Audio) ? AVMEDIA_TYPE_AUDIO
                                                            : AVMEDIA_TYPE_UNKNOWN;
    return av_find_best_stream(m_format, avType, -1, -1, nullptr, 0);
}

const AVCodecParameters *MediaSource::codecParameters(int streamIndex) const
{
    if (!m_format || streamIndex < 0 || streamIndex >= int(m_format->nb_streams))
        return nullptr;
    return m_format->streams[streamIndex]->codecpar;
}

qint64 MediaSource::durationUs() const
{
    if (!m_format || m_format->duration <= 0)
        return 0;
    return m_format->duration;
}

QString MediaSource::lastError() const
{
    return m_error;
}

int MediaSource::interruptCallback(void *opaque)
{
    auto *self = static_cast<MediaSource *>(opaque);
    return self && (self->m_interrupt.load() || (self->m_timeout && self->m_deadline.hasExpired())) ? 1 : 0;
}

namespace {

#if defined(Q_OS_WIN)
QList<SourceSpec> listDshowDevices(SourceKind kind)
{
    using Microsoft::WRL::ComPtr;
    QList<SourceSpec> out;
    if (!av_find_input_format("dshow"))
        return out;

    // FFmpeg scans both categories on every query and logs an error for an
    // empty category. DirectShow distinguishes "no devices" from real errors.
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) {
        qCWarning(lcMedia) << "COM initialization for capture devices failed" << Qt::hex << init;
        return out;
    }
    const auto releaseCom = qScopeGuard([init] {
        if (SUCCEEDED(init))
            CoUninitialize();
    });

    ComPtr<ICreateDevEnum> devices;
    HRESULT hr = CoCreateInstance(CLSID_SystemDeviceEnum, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_ICreateDevEnum, reinterpret_cast<void **>(devices.GetAddressOf()));
    if (FAILED(hr)) {
        qCWarning(lcMedia) << "DirectShow device enumerator unavailable" << Qt::hex << hr;
        return out;
    }

    const bool audio = kind == SourceKind::Microphone;
    const auto &category = audio ? CLSID_AudioInputDeviceCategory : CLSID_VideoInputDeviceCategory;
    ComPtr<IEnumMoniker> entries;
    hr = devices->CreateClassEnumerator(category, entries.GetAddressOf(), 0);
    if (hr == S_FALSE)
        return out;
    if (FAILED(hr) || !entries) {
        qCWarning(lcMedia) << "Cannot list DirectShow inputs" << (audio ? "audio" : "video")
                           << Qt::hex << hr;
        return out;
    }

    ComPtr<IBindCtx> context;
    CreateBindCtx(0, context.GetAddressOf());
    ComPtr<IMoniker> item;
    while ((hr = entries->Next(1, item.ReleaseAndGetAddressOf(), nullptr)) == S_OK) {
        QString label;
        ComPtr<IPropertyBag> bag;
        if (SUCCEEDED(item->BindToStorage(context.Get(), nullptr, IID_IPropertyBag,
                                         reinterpret_cast<void **>(bag.GetAddressOf())))) {
            VARIANT value;
            VariantInit(&value);
            if (SUCCEEDED(bag->Read(L"FriendlyName", &value, nullptr)) && value.vt == VT_BSTR)
                label = QString::fromWCharArray(value.bstrVal);
            VariantClear(&value);
        }

        // FFmpeg's alternative device names use underscores in place of
        // colons. These IDs distinguish devices with identical friendly names.
        QString id;
        LPOLESTR moniker = nullptr;
        if (context && SUCCEEDED(item->GetDisplayName(context.Get(), nullptr, &moniker))) {
            id = QString::fromWCharArray(moniker).replace(':', '_');
            CoTaskMemFree(moniker);
        }
        if (id.isEmpty())
            id = label;
        if (id.isEmpty())
            continue;
        SourceSpec spec;
        spec.kind = kind;
        spec.format = QStringLiteral("dshow");
        spec.location = (audio ? QStringLiteral("audio=") : QStringLiteral("video=")) + id;
        spec.displayName = label.isEmpty() ? id : label;
        out.append(spec);
    }
    if (FAILED(hr))
        qCWarning(lcMedia) << "DirectShow enumeration interrupted" << Qt::hex << hr;
    return out;
}
#endif

} // namespace

QList<SourceSpec> MediaSource::enumerateCameras()
{
    ensureFfmpeg();
    QList<SourceSpec> out;
#if defined(Q_OS_LINUX)
    const AVInputFormat *fmt = av_find_input_format("v4l2");
    if (!fmt)
        return out;
    AVDeviceInfoList *list = nullptr;
    if (avdevice_list_input_sources(fmt, nullptr, nullptr, &list) < 0 || !list)
        return out;
    for (int i = 0; i < list->nb_devices; ++i) {
        const AVDeviceInfo *dev = list->devices[i];
        if (!dev)
            continue;
        SourceSpec spec;
        spec.kind = SourceKind::Camera;
        spec.format = QStringLiteral("v4l2");
        spec.location = QString::fromUtf8(dev->device_name);
        spec.displayName = QString::fromUtf8(dev->device_description ? dev->device_description
                                                                      : dev->device_name);
        out.append(spec);
    }
    avdevice_free_list_devices(&list);
#elif defined(Q_OS_WIN)
    out = listDshowDevices(SourceKind::Camera);
#endif
    return out;
}

QList<SourceSpec> MediaSource::enumerateMicrophones()
{
    ensureFfmpeg();
    QList<SourceSpec> out;
#if defined(Q_OS_LINUX)
    SourceSpec def;
    def.kind = SourceKind::Microphone;
    def.format = QStringLiteral("pulse");
    def.location = QStringLiteral("default");
    def.displayName = QStringLiteral("Default microphone");
    out.append(def);

    const AVInputFormat *fmt = av_find_input_format("pulse");
    if (fmt) {
        AVDeviceInfoList *list = nullptr;
        if (avdevice_list_input_sources(fmt, nullptr, nullptr, &list) >= 0 && list) {
            for (int i = 0; i < list->nb_devices; ++i) {
                const AVDeviceInfo *dev = list->devices[i];
                if (!dev)
                    continue;
                const QString name = QString::fromUtf8(dev->device_name);
                if (name == QLatin1String("default"))
                    continue;
                SourceSpec spec;
                spec.kind = SourceKind::Microphone;
                spec.format = QStringLiteral("pulse");
                spec.location = name;
                spec.displayName = QString::fromUtf8(dev->device_description
                                                         ? dev->device_description
                                                         : dev->device_name);
                out.append(spec);
            }
            avdevice_free_list_devices(&list);
        }
    }
#elif defined(Q_OS_WIN)
    out = listDshowDevices(SourceKind::Microphone);
#endif
    return out;
}

QList<SourceSpec> MediaSource::enumerateScreens()
{
    ensureFfmpeg();
    QList<SourceSpec> out;
    SourceSpec primary = defaultScreen();
    if (!primary.location.isEmpty())
        out.append(primary);
    return out;
}

SourceSpec MediaSource::defaultCamera()
{
    const QList<SourceSpec> cams = enumerateCameras();
    if (!cams.isEmpty())
        return cams.first();
#if defined(Q_OS_LINUX)
    SourceSpec cam;
    cam.kind = SourceKind::Camera;
    cam.format = QStringLiteral("v4l2");
    cam.location = QStringLiteral("/dev/video0");
    cam.displayName = QStringLiteral("Camera");
    return cam;
#elif defined(Q_OS_WIN)
    SourceSpec cam;
    cam.kind = SourceKind::Camera;
    cam.format = QStringLiteral("dshow");
    cam.displayName = QStringLiteral("Camera");
    return cam;
#else
    return {};
#endif
}

SourceSpec MediaSource::defaultMicrophone()
{
    const QList<SourceSpec> mics = enumerateMicrophones();
    if (!mics.isEmpty())
        return mics.first();
#if defined(Q_OS_LINUX)
    SourceSpec mic;
    mic.kind = SourceKind::Microphone;
    mic.format = QStringLiteral("pulse");
    mic.location = QStringLiteral("default");
    mic.displayName = QStringLiteral("Default microphone");
    return mic;
#elif defined(Q_OS_WIN)
    SourceSpec mic;
    mic.kind = SourceKind::Microphone;
    mic.format = QStringLiteral("dshow");
    mic.displayName = QStringLiteral("Microphone");
    return mic;
#else
    return {};
#endif
}

SourceSpec MediaSource::defaultScreen()
{
    ensureFfmpeg();
    SourceSpec screen;
    screen.kind = SourceKind::Screen;
    screen.displayName = QStringLiteral("Entire screen");
#if defined(Q_OS_WIN)
    // Prefer gdigrab; fall back to ddagrab (DXGI) on newer FFmpeg builds.
    if (findDemuxer("gdigrab")) {
        screen.format = QStringLiteral("gdigrab");
        screen.location = QStringLiteral("desktop");
    } else if (findDemuxer("ddagrab")) {
        screen.format = QStringLiteral("ddagrab");
        screen.location = QStringLiteral("0");
    } else {
        return {};
    }
    screen.options.insert(QStringLiteral("framerate"), QStringLiteral("15"));
#elif defined(Q_OS_LINUX)
    screen.format = QStringLiteral("x11grab");
    const QByteArray display = qgetenv("DISPLAY");
    screen.location = display.isEmpty() ? QStringLiteral(":0.0") : QString::fromLocal8Bit(display);
    screen.options.insert(QStringLiteral("framerate"), QStringLiteral("15"));
#else
    return {};
#endif
    return screen;
}

QList<SourceSpec> MediaSource::enumerateSystemAudio(const QList<SourceSpec> &inputs)
{
    Q_UNUSED(inputs)
    ensureFfmpeg();
    QList<SourceSpec> out;
#if defined(Q_OS_LINUX)
    SourceSpec monitor;
    monitor.kind = SourceKind::Microphone;
    monitor.format = QStringLiteral("pulse");
    monitor.location = QStringLiteral("default.monitor");
    monitor.displayName = QStringLiteral("System output (speakers)");
    out.append(monitor);

    const AVInputFormat *fmt = av_find_input_format("pulse");
    if (fmt) {
        AVDeviceInfoList *list = nullptr;
        if (avdevice_list_input_sources(fmt, nullptr, nullptr, &list) >= 0 && list) {
            for (int i = 0; i < list->nb_devices; ++i) {
                const AVDeviceInfo *dev = list->devices[i];
                if (!dev || !dev->device_name)
                    continue;
                const QString name = QString::fromUtf8(dev->device_name);
                if (!name.endsWith(QLatin1String(".monitor")) || name == QLatin1String("default.monitor"))
                    continue;
                SourceSpec spec;
                spec.kind = SourceKind::Microphone;
                spec.format = QStringLiteral("pulse");
                spec.location = name;
                const QString desc = QString::fromUtf8(dev->device_description
                                                           ? dev->device_description
                                                           : dev->device_name);
                spec.displayName = QStringLiteral("System output — %1").arg(desc);
                out.append(spec);
            }
            avdevice_free_list_devices(&list);
        }
    }
#elif defined(Q_OS_WIN)
    // Native loopback is independent of DirectShow recording drivers.
    SourceSpec loopback;
    loopback.kind = SourceKind::Microphone;
    loopback.format = "wasapi";
    loopback.location = "default";
    loopback.displayName = QStringLiteral("Computer audio — default output");
    out.append(loopback);
    for (const auto &dev : QMediaDevices::audioOutputs()) {
        if (dev.id().isEmpty()) continue;
        loopback.location = QString::fromUtf8(dev.id());
        loopback.displayName = QStringLiteral("Computer audio — %1").arg(dev.description());
        out.append(loopback);
    }

    // Classic loopback / virtual-cable dshow devices (Stereo Mix, VB-Cable, etc.).
    for (const SourceSpec &mic : inputs) {
        const QString hay = (mic.displayName + QLatin1Char(' ') + mic.location).toLower();
        if (hay.contains(QStringLiteral("stereo mix")) || hay.contains(QStringLiteral("wave out"))
            || hay.contains(QStringLiteral("what u hear")) || hay.contains(QStringLiteral("loopback"))
            || hay.contains(QStringLiteral("cable")) || hay.contains(QStringLiteral("vb-audio"))) {
            SourceSpec sys = mic;
            if (!sys.displayName.startsWith(QStringLiteral("System")))
                sys.displayName = QStringLiteral("System — %1").arg(mic.displayName);
            out.append(sys);
        }
    }

#endif
    return out;
}

SourceSpec MediaSource::defaultSystemAudio()
{
    const QList<SourceSpec> list = enumerateSystemAudio(enumerateMicrophones());
    if (!list.isEmpty())
        return list.first();
    return {};
}

} // namespace qm
