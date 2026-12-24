#pragma once

// WASAPI shared-mode capture on the existing CaptureWorker thread.
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <wrl/client.h>
#include <QScopeGuard>
#include <QThread>
#include <cstring>

namespace qm {
template<class Stopping, class Deliver>
QString captureEndpoint(const QString &endpoint, Stopping stopped, Deliver deliver)
{
    using Microsoft::WRL::ComPtr;
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) return QStringLiteral("Cannot initialize Windows audio.");
    const auto releaseCom = qScopeGuard([&] { if (SUCCEEDED(init)) CoUninitialize(); });
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> reader;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices))))
        return QStringLiteral("Cannot access Windows audio endpoints.");
    const HRESULT open = endpoint == "default"
        ? devices->GetDefaultAudioEndpoint(eRender, eConsole, &device)
        : devices->GetDevice(reinterpret_cast<LPCWSTR>(endpoint.utf16()), &device);
    if (FAILED(open) || FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)))
        return QStringLiteral("The selected speaker output is unavailable.");
    WAVEFORMATEX *fmt = nullptr;
    if (FAILED(client->GetMixFormat(&fmt))) return QStringLiteral("Cannot read speaker format.");
    const auto releaseFormat = qScopeGuard([&] { CoTaskMemFree(fmt); });
    WORD tag = fmt->wFormatTag;
    if (tag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= 22)
        tag = WORD(reinterpret_cast<WAVEFORMATEXTENSIBLE *>(fmt)->SubFormat.Data1);
    const bool floating = tag == WAVE_FORMAT_IEEE_FLOAT && fmt->wBitsPerSample == 32;
    const bool pcm = tag == WAVE_FORMAT_PCM && (fmt->wBitsPerSample == 16 || fmt->wBitsPerSample == 24 || fmt->wBitsPerSample == 32);
    if ((!floating && !pcm) || !fmt->nChannels || fmt->nBlockAlign != fmt->nChannels * (fmt->wBitsPerSample / 8))
        return QStringLiteral("Unsupported speaker format. Choose another output.");
    if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 1000000, 0, fmt, nullptr))
        || FAILED(client->GetService(IID_PPV_ARGS(&reader))) || FAILED(client->Start()))
        return QStringLiteral("Cannot start system audio. Check the Windows playback device.");
    const auto stop = qScopeGuard([&] { client->Stop(); });
    while (!stopped()) {
        UINT32 frames = 0;
        BYTE *data = nullptr;
        DWORD flags = 0;
        const auto hr = reader->GetBuffer(&data,&frames,&flags,nullptr,nullptr);
        if (hr == AUDCLNT_S_BUFFER_EMPTY) { QThread::msleep(4); continue; }
        if (FAILED(hr)) return QStringLiteral("Speaker output changed. Select the device again.");
        const auto release = qScopeGuard([&] { reader->ReleaseBuffer(frames); });
        if (!frames) continue;
        auto frame = makeFrame();
        if (!frame) break;
        frame->nb_samples = int(frames);
        frame->sample_rate = int(fmt->nSamplesPerSec);
        av_channel_layout_default(&frame->ch_layout, fmt->nChannels);
        frame->format = floating ? AV_SAMPLE_FMT_FLT : fmt->wBitsPerSample == 16 ? AV_SAMPLE_FMT_S16 : AV_SAMPLE_FMT_S32;
        if (av_frame_get_buffer(frame.get(), 0) < 0) break;
        if (!data || (flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
            av_samples_set_silence(frame->extended_data,0,int(frames),fmt->nChannels,AVSampleFormat(frame->format));
        } else if (fmt->wBitsPerSample == 24) {
            auto *dest = frame->data[0];
            for (UINT32 i = 0; i < frames * fmt->nChannels; ++i) {
                dest[4*i] = 0;
                std::memcpy(dest+4*i+1,data+3*i,3);
            }
        } else {
            std::memcpy(frame->data[0],data,size_t(frames) * fmt->nBlockAlign);
        }
        deliver(frame);
    }
    return {};
}
} // namespace qm
