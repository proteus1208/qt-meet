#pragma once

// WASAPI shared-mode capture on the existing CaptureWorker thread.
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <wrl/client.h>
#include <QScopeGuard>
#include <QElapsedTimer>
#include <QThread>
#include <cstring>
#include <atomic>
#include <QLibrary>

namespace qm {
// The bundled MinGW SDK has mmdeviceapi but no audioclientactivationparams.h.
// Windows build 20348+ can exclude QtMeet and its children across outputs.
// See Microsoft's ApplicationLoopback sample and AUDIOCLIENT_ACTIVATION_PARAMS.
class LoopbackActivation final : public IActivateAudioInterfaceCompletionHandler, public IAgileObject
{
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void **out) override {
        if (!out) return E_POINTER;
        *out=nullptr;
        if (iid==__uuidof(IUnknown) || iid==__uuidof(IActivateAudioInterfaceCompletionHandler))
            *out=static_cast<IActivateAudioInterfaceCompletionHandler *>(this);
        else if (iid==__uuidof(IAgileObject)) *out=static_cast<IAgileObject *>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto count=--refs;
        if (!count) delete this;
        return count;
    }
    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation *operation) override {
        Microsoft::WRL::ComPtr<IUnknown> out;
        HRESULT result=E_FAIL;
        if (SUCCEEDED(operation->GetActivateResult(&result,&out)) && SUCCEEDED(result) && out)
            out.As(&client);
        SetEvent(ready);
        return S_OK;
    }
    HANDLE ready=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    Microsoft::WRL::ComPtr<IAudioClient> client;
private:
    ~LoopbackActivation() { if (ready) CloseHandle(ready); }
    std::atomic<ULONG> refs{1};
};

template<class Stopping>
bool activateOtherApps(Microsoft::WRL::ComPtr<IAudioClient> &result,Stopping stopped)
{
    using Microsoft::WRL::ComPtr;
    static const auto activate=reinterpret_cast<decltype(&ActivateAudioInterfaceAsync)>(
            QLibrary::resolve("Mmdevapi","ActivateAudioInterfaceAsync"));
    if (!activate) return false;
    ComPtr<LoopbackActivation> callback;
    callback.Attach(new LoopbackActivation);
    if (!callback->ready) return false;
    struct { DWORD type, pid, mode; } params{1,GetCurrentProcessId(),1}; // PROCESS_LOOPBACK, EXCLUDE_TARGET_PROCESS_TREE
    PROPVARIANT input{};
    input.vt=VT_BLOB;
    input.blob={sizeof(params),reinterpret_cast<BYTE *>(&params)};
    ComPtr<IActivateAudioInterfaceAsyncOperation> task;
    if (FAILED(activate(L"VAD\\Process_Loopback",__uuidof(IAudioClient),&input,callback.Get(),&task))) return false;
    for (int i=0;i<150 && !stopped();++i) {
        if (WaitForSingleObject(callback->ready,20)!=WAIT_OBJECT_0) continue;
        result=callback->client;
        return result.Get()!=nullptr;
    }
    return false;
}

template<class Stopping, class Deliver>
QString captureEndpoint(const QString &endpoint, Stopping stopped, Deliver deliver, bool continuous)
{
    using Microsoft::WRL::ComPtr;
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) return QStringLiteral("Cannot initialize Windows audio.");
    const auto releaseCom = qScopeGuard([&] { if (SUCCEEDED(init)) CoUninitialize(); });
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> reader;
    WAVEFORMATEX mix{WAVE_FORMAT_PCM,2,48000,192000,4,16,0};
    WAVEFORMATEX *fmt=nullptr;
    DWORD options=AUDCLNT_STREAMFLAGS_LOOPBACK;
    if (endpoint=="other-apps") {
        // Never silently broaden capture to include the call if activation fails.
        if (!activateOtherApps(client,stopped))
            return QStringLiteral("Cannot start app audio. Screen sharing continues without computer sound.");
        fmt=&mix;
        options|=AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM;
    } else {
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices))))
            return QStringLiteral("Cannot access Windows audio endpoints.");
        const HRESULT open = endpoint == "default"
            ? devices->GetDefaultAudioEndpoint(eRender, eConsole, &device)
            : devices->GetDevice(reinterpret_cast<LPCWSTR>(endpoint.utf16()), &device);
        if (FAILED(open) || FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)))
            return QStringLiteral("The selected speaker output is unavailable.");
        if (FAILED(client->GetMixFormat(&fmt))) return QStringLiteral("Cannot read speaker format.");
    }
    const auto releaseFormat = qScopeGuard([&] { if (fmt!=&mix) CoTaskMemFree(fmt); });
    WORD tag = fmt->wFormatTag;
    if (tag == WAVE_FORMAT_EXTENSIBLE && fmt->cbSize >= 22)
        tag = WORD(reinterpret_cast<WAVEFORMATEXTENSIBLE *>(fmt)->SubFormat.Data1);
    const bool floating = tag == WAVE_FORMAT_IEEE_FLOAT && fmt->wBitsPerSample == 32;
    const bool pcm = tag == WAVE_FORMAT_PCM && (fmt->wBitsPerSample == 16 || fmt->wBitsPerSample == 24 || fmt->wBitsPerSample == 32);
    if ((!floating && !pcm) || !fmt->nChannels || fmt->nBlockAlign != fmt->nChannels * (fmt->wBitsPerSample / 8))
        return QStringLiteral("Unsupported speaker format. Choose another output.");
    if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, options, 1000000, 0, fmt, nullptr))
        || FAILED(client->GetService(IID_PPV_ARGS(&reader))) || FAILED(client->Start()))
        return QStringLiteral("Cannot start system audio. Check the Windows playback device.");
    const auto stop = qScopeGuard([&] { client->Stop(); });
    QElapsedTimer clock;
    clock.start();
    qint64 nextSilentFrame=60;
    while (!stopped()) {
        UINT32 frames = 0;
        BYTE *data = nullptr;
        DWORD flags = 0;
        const auto hr = reader->GetBuffer(&data,&frames,&flags,nullptr,nullptr);
        if (FAILED(hr)) return QStringLiteral("Speaker output changed. Select the device again.");
        const bool empty=hr==AUDCLNT_S_BUFFER_EMPTY;
        if (empty) {
            // WASAPI can stop producing buffers when nothing is playing.
            // Keep a published Opus track alive without masking device errors.
            const auto now=clock.elapsed();
            if (!continuous || now<nextSilentFrame) { QThread::msleep(4); continue; }
            nextSilentFrame=qMax(nextSilentFrame+20,now+10);
            frames=fmt->nSamplesPerSec/50;
            data=nullptr;
        } else if (continuous) nextSilentFrame=clock.elapsed()+60;
        const auto release = qScopeGuard([&] { if (!empty) reader->ReleaseBuffer(frames); });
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
