#include "audio_engine.h"

#include "audio_pipeline.h"
#include "com_utils.h"

#include <windows.h>
#include <audioclient.h>
#include <avrt.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmdeviceapi.h>
#include <propidl.h>
#include <propvarutil.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <process.h>

namespace {
class EndpointVolumeWatcher final : public IAudioEndpointVolumeCallback {
public:
    EndpointVolumeWatcher(std::atomic<int>& volumePercent, std::atomic<bool>& muted) noexcept
        : volumePercent_(volumePercent), muted_(muted) {}

    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&references_));
    }

    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG count = static_cast<ULONG>(InterlockedDecrement(&references_));
        if (count == 0) {
            delete this;
        }
        return count;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
        if (!object) {
            return E_POINTER;
        }
        if (id == __uuidof(IUnknown) || id == __uuidof(IAudioEndpointVolumeCallback)) {
            *object = static_cast<IAudioEndpointVolumeCallback*>(this);
            AddRef();
            return S_OK;
        }
        *object = nullptr;
        return E_NOINTERFACE;
    }

    HRESULT STDMETHODCALLTYPE OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA data) override {
        if (data) {
            const int percent = static_cast<int>(std::lround(std::clamp(data->fMasterVolume, 0.0f, 1.0f) * 100.0f));
            volumePercent_.store(percent, std::memory_order_relaxed);
            muted_.store(data->bMuted != FALSE, std::memory_order_relaxed);
        }
        return S_OK;
    }

private:
    std::atomic<int>& volumePercent_;
    std::atomic<bool>& muted_;
    LONG references_ = 1;
};

struct StreamResources {
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> captureDevice;
    ComPtr<IMMDevice> renderDevice;
    ComPtr<IAudioClient3> captureClient;
    ComPtr<IAudioClient3> renderClient;
    ComPtr<IAudioCaptureClient> capture;
    ComPtr<IAudioRenderClient> render;
    ComPtr<IAudioEndpointVolume> endpointVolume;
    ComPtr<EndpointVolumeWatcher> volumeWatcher;
    bool volumeCallbackRegistered = false;
    CoTaskMemPtr<WAVEFORMATEX> captureFormat;
    CoTaskMemPtr<WAVEFORMATEX> renderFormat;
    UniqueHandle captureEvent;
    UniqueHandle renderEvent;
    HANDLE mmcss = nullptr;
    bool captureStarted = false;
    bool renderStarted = false;

    ~StreamResources() {
        if (captureStarted && captureClient) {
            captureClient->Stop();
        }
        if (renderStarted && renderClient) {
            renderClient->Stop();
        }
        if (volumeCallbackRegistered && endpointVolume && volumeWatcher) {
            endpointVolume->UnregisterControlChangeNotify(volumeWatcher.Get());
            volumeCallbackRegistered = false;
        }
        volumeWatcher.Reset();
        endpointVolume.Reset();
        if (mmcss) {
            AvRevertMmThreadCharacteristics(mmcss);
            mmcss = nullptr;
        }
    }
};

struct StreamInitResult {
    HRESULT hr = E_FAIL;
    UINT32 periodFrames = 0;
    bool rawMode = false;
    bool unsupportedFormat = false;
    PcmFormat pcmFormat{};
};

HRESULT ApplyClientProperties(IAudioClient3* client, AUDIO_STREAM_CATEGORY category, bool raw) {
    AudioClientProperties properties{};
    properties.cbSize = sizeof(properties);
    properties.bIsOffload = FALSE;
    properties.eCategory = category;
    properties.Options = raw ? AUDCLNT_STREAMOPTIONS_RAW : AUDCLNT_STREAMOPTIONS_NONE;
    return client->SetClientProperties(&properties);
}

UINT32 QueryLowestPeriod(IAudioClient3* client, const WAVEFORMATEX* format) {
    UINT32 defaultFrames = 0;
    UINT32 fundamentalFrames = 0;
    UINT32 minimumFrames = 0;
    UINT32 maximumFrames = 0;
    if (FAILED(client->GetSharedModeEnginePeriod(
            format, &defaultFrames, &fundamentalFrames, &minimumFrames, &maximumFrames)) ||
        fundamentalFrames == 0 || minimumFrames == 0 || maximumFrames < minimumFrames) {
        return 0;
    }
    UINT32 period = (minimumFrames + fundamentalFrames - 1) / fundamentalFrames * fundamentalFrames;
    if (period > maximumFrames) {
        period = maximumFrames / fundamentalFrames * fundamentalFrames;
    }
    return (period >= minimumFrames && period <= maximumFrames) ? period : 0;
}

StreamInitResult TryInitializeStream(
    IMMDevice* device,
    ComPtr<IAudioClient3>& client,
    CoTaskMemPtr<WAVEFORMATEX>& mixFormat,
    AUDIO_STREAM_CATEGORY category,
    bool rawMode) {
    StreamInitResult outcome;
    outcome.rawMode = rawMode;

    // 1. Try low-period shared audio stream first.
    outcome.hr = device->Activate(__uuidof(IAudioClient3), CLSCTX_ALL, nullptr, client.AddressOf());
    if (FAILED(outcome.hr)) {
        return outcome;
    }
    outcome.hr = ApplyClientProperties(client.Get(), category, rawMode);
    if (FAILED(outcome.hr)) {
        client.Reset();
        return outcome;
    }
    outcome.hr = client->GetMixFormat(mixFormat.AddressOf());
    if (FAILED(outcome.hr)) {
        client.Reset();
        return outcome;
    }
    if (!DescribePcmFormat(*mixFormat, outcome.pcmFormat)) {
        outcome.unsupportedFormat = true;
        outcome.hr = AUDCLNT_E_UNSUPPORTED_FORMAT;
        client.Reset();
        return outcome;
    }

    const UINT32 period = QueryLowestPeriod(client.Get(), mixFormat.Get());
    if (period > 0) {
        outcome.hr = client->InitializeSharedAudioStream(
            AUDCLNT_STREAMFLAGS_EVENTCALLBACK, period, mixFormat.Get(), nullptr);
        if (SUCCEEDED(outcome.hr)) {
            outcome.periodFrames = period;
            return outcome;
        }
    }

    // 2. Fallback to standard shared initialization keeping the same category & raw option.
    client.Reset();
    mixFormat.Reset();
    outcome.hr = device->Activate(__uuidof(IAudioClient3), CLSCTX_ALL, nullptr, client.AddressOf());
    if (FAILED(outcome.hr)) {
        return outcome;
    }
    outcome.hr = ApplyClientProperties(client.Get(), category, rawMode);
    if (FAILED(outcome.hr)) {
        client.Reset();
        return outcome;
    }
    outcome.hr = client->GetMixFormat(mixFormat.AddressOf());
    if (FAILED(outcome.hr)) {
        client.Reset();
        return outcome;
    }
    if (!DescribePcmFormat(*mixFormat, outcome.pcmFormat)) {
        outcome.unsupportedFormat = true;
        outcome.hr = AUDCLNT_E_UNSUPPORTED_FORMAT;
        client.Reset();
        return outcome;
    }
    outcome.hr = client->Initialize(
        AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_NOPERSIST,
        0,
        0,
        mixFormat.Get(),
        nullptr);
    outcome.periodFrames = 0;
    if (FAILED(outcome.hr)) {
        client.Reset();
    }
    return outcome;
}

StreamInitResult InitializeCaptureStream(
    IMMDevice* device,
    ComPtr<IAudioClient3>& client,
    CoTaskMemPtr<WAVEFORMATEX>& mixFormat) {
    // Prefer RAW capture with AudioCategory_Other to bypass driver/OS voice APOs (AGC/AEC).
    StreamInitResult outcome = TryInitializeStream(device, client, mixFormat, AudioCategory_Other, true);
    if (SUCCEEDED(outcome.hr) || outcome.unsupportedFormat) {
        return outcome;
    }
    // Graceful fallback: still use AudioCategory_Other (never AudioCategory_GameChat).
    return TryInitializeStream(device, client, mixFormat, AudioCategory_Other, false);
}

StreamInitResult InitializeRenderStream(
    IMMDevice* device,
    ComPtr<IAudioClient3>& client,
    CoTaskMemPtr<WAVEFORMATEX>& mixFormat) {
    // Use AudioCategory_Other to avoid triggering Windows communications ducking.
    return TryInitializeStream(device, client, mixFormat, AudioCategory_Other, false);
}

std::wstring FormatRunningStatus(UINT32 renderPeriod, uint32_t sampleRate, bool rawCapture) {
    std::wstring status;
    if (renderPeriod > 0 && sampleRate > 0) {
        wchar_t text[64];
        _snwprintf(text, 63, L"正在监听 · %.2f ms", 1000.0 * renderPeriod / sampleRate);
        text[63] = L'\0';
        status = text;
    } else {
        status = L"正在监听 · 默认周期";
    }
    if (rawCapture) {
        status += L" · 原始";
    }
    return status;
}
} // namespace

struct AudioEngine::Impl {
    UniqueHandle workerHandle;
    UniqueHandle stopEvent;
    UniqueHandle startDoneEvent;
    std::wstring startInputId;
    bool startSucceeded = false;
    std::wstring startMessage;
    AudioEventCallback callback = nullptr;
    void* context = nullptr;
    std::atomic<float> volume{0.5f};
    std::atomic<bool> noiseGate{false};
    std::atomic<int> noiseGateThresholdDb{-50};
    std::atomic<bool> running{false};
    std::atomic<float> inputPeak{0.0f};
    std::atomic<int> micVolumePercent{-1};
    std::atomic<bool> micMuted{false};
    std::atomic<double> streamPeriodMs{0.0};
    std::atomic<bool> streamRawCapture{false};

    ~Impl() { Stop(); }

    static unsigned __stdcall ThreadEntry(void* param) {
        static_cast<Impl*>(param)->Run();
        return 0;
    }

    void SignalStart(bool succeeded, const std::wstring& message = {}) {
        startSucceeded = succeeded;
        startMessage = message;
        if (startDoneEvent) {
            SetEvent(startDoneEvent.Get());
        }
    }

    void Notify(AudioState state, const std::wstring& message) {
        if (callback) {
            callback(state, message, context);
        }
    }

    void RecordPeak(float peak) noexcept {
        float current = inputPeak.load(std::memory_order_relaxed);
        while (peak > current &&
               !inputPeak.compare_exchange_weak(
                   current, peak, std::memory_order_relaxed, std::memory_order_relaxed)) {
        }
    }

    void ResetTelemetry() noexcept {
        inputPeak.store(0.0f, std::memory_order_relaxed);
        micVolumePercent.store(-1, std::memory_order_relaxed);
        micMuted.store(false, std::memory_order_relaxed);
        streamPeriodMs.store(0.0, std::memory_order_relaxed);
        streamRawCapture.store(false, std::memory_order_relaxed);
    }

    void AttachMicHealthWatcher(StreamResources& resources) {
        HRESULT hr = resources.captureDevice->Activate(
            __uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, resources.endpointVolume.AddressOf());
        if (FAILED(hr) || !resources.endpointVolume) {
            return;
        }

        float level = 0.0f;
        if (SUCCEEDED(resources.endpointVolume->GetMasterVolumeLevelScalar(&level))) {
            const int percent = static_cast<int>(std::lround(std::clamp(level, 0.0f, 1.0f) * 100.0f));
            micVolumePercent.store(percent, std::memory_order_relaxed);
        }
        BOOL muted = FALSE;
        if (SUCCEEDED(resources.endpointVolume->GetMute(&muted))) {
            micMuted.store(muted != FALSE, std::memory_order_relaxed);
        }

        resources.volumeWatcher.Attach(new EndpointVolumeWatcher(micVolumePercent, micMuted));
        hr = resources.endpointVolume->RegisterControlChangeNotify(resources.volumeWatcher.Get());
        if (SUCCEEDED(hr)) {
            resources.volumeCallbackRegistered = true;
        } else {
            resources.volumeWatcher.Reset();
            resources.endpointVolume.Reset();
        }
    }

    bool ListInputs(std::vector<InputDevice>& devices, std::wstring& error) {
        devices.clear();
        ComApartment apartment;
        if (!apartment.usable()) {
            error = MakeError(L"无法初始化音频组件", apartment.result());
            return false;
        }

        ComPtr<IMMDeviceEnumerator> enumerator;
        HRESULT result = CoCreateInstance(
            __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
            __uuidof(IMMDeviceEnumerator), enumerator.AddressOf());
        if (FAILED(result)) {
            error = MakeError(L"无法访问音频设备", result);
            return false;
        }

        ComPtr<IMMDeviceCollection> collection;
        result = enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, collection.AddressOf());
        if (FAILED(result)) {
            error = MakeError(L"无法枚举麦克风", result);
            return false;
        }

        UINT count = 0;
        result = collection->GetCount(&count);
        if (FAILED(result)) {
            error = MakeError(L"无法读取麦克风数量", result);
            return false;
        }
        for (UINT index = 0; index < count; ++index) {
            ComPtr<IMMDevice> device;
            if (FAILED(collection->Item(index, device.AddressOf()))) {
                continue;
            }

            CoTaskMemPtr<wchar_t> id;
            if (FAILED(device->GetId(id.AddressOf())) || !id) {
                continue;
            }

            ComPtr<IPropertyStore> properties;
            std::wstring name = L"麦克风";
            if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, properties.AddressOf()))) {
                PROPVARIANT value;
                PropVariantInit(&value);
                if (SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &value)) && value.pwszVal) {
                    name = value.pwszVal;
                }
                PropVariantClear(&value);
            }
            devices.push_back({id.Get(), name});
        }
        return true;
    }

    bool Start(
        const std::wstring& inputId,
        AudioEventCallback eventCallback,
        void* eventContext,
        std::wstring& statusOrError) {
        Stop();
        if (inputId.empty()) {
            statusOrError = L"请选择麦克风";
            return false;
        }
        stopEvent.Reset(CreateEventW(nullptr, FALSE, FALSE, nullptr));
        startDoneEvent.Reset(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        if (!stopEvent || !startDoneEvent) {
            stopEvent.Reset();
            startDoneEvent.Reset();
            statusOrError = L"无法创建音频同步事件";
            return false;
        }

        callback = eventCallback;
        context = eventContext;
        startInputId = inputId;
        startSucceeded = false;
        startMessage.clear();
        ResetTelemetry();

        const uintptr_t handle = _beginthreadex(nullptr, 0, &Impl::ThreadEntry, this, 0, nullptr);
        if (handle == 0) {
            stopEvent.Reset();
            startDoneEvent.Reset();
            statusOrError = L"无法创建音频线程";
            return false;
        }
        workerHandle.Reset(reinterpret_cast<HANDLE>(handle));

        WaitForSingleObject(startDoneEvent.Get(), INFINITE);
        const bool succeeded = startSucceeded;
        statusOrError = startMessage;
        startDoneEvent.Reset();
        if (!succeeded) {
            Stop();
            return false;
        }
        return true;
    }

    void Stop() noexcept {
        if (stopEvent) {
            SetEvent(stopEvent.Get());
        }
        if (workerHandle) {
            WaitForSingleObject(workerHandle.Get(), INFINITE);
            workerHandle.Reset();
        }
        stopEvent.Reset();
        startDoneEvent.Reset();
        running.store(false, std::memory_order_relaxed);
        ResetTelemetry();
    }

    void Run() {
        const std::wstring inputId = startInputId;
        ComApartment apartment;
        if (!apartment.usable()) {
            SignalStart(false, MakeError(L"无法初始化音频线程", apartment.result()));
            return;
        }

        StreamResources resources;
        HRESULT result = CoCreateInstance(
            __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
            __uuidof(IMMDeviceEnumerator), resources.enumerator.AddressOf());
        if (FAILED(result)) {
            SignalStart(false, MakeError(L"无法访问音频设备", result));
            return;
        }
        result = resources.enumerator->GetDevice(inputId.c_str(), resources.captureDevice.AddressOf());
        if (FAILED(result)) {
            SignalStart(false, MakeError(L"所选麦克风不可用", result));
            return;
        }
        result = resources.enumerator->GetDefaultAudioEndpoint(
            eRender, eMultimedia, resources.renderDevice.AddressOf());
        if (FAILED(result)) {
            SignalStart(false, MakeError(L"没有可用的默认输出设备", result));
            return;
        }

        const StreamInitResult captureInit = InitializeCaptureStream(
            resources.captureDevice.Get(), resources.captureClient, resources.captureFormat);
        if (captureInit.unsupportedFormat) {
            SignalStart(false, L"遇到了不支持的麦克风音频格式");
            return;
        }
        if (FAILED(captureInit.hr)) {
            SignalStart(false, MakeError(L"无法初始化麦克风共享流", captureInit.hr));
            return;
        }

        const StreamInitResult renderInit = InitializeRenderStream(
            resources.renderDevice.Get(), resources.renderClient, resources.renderFormat);
        if (renderInit.unsupportedFormat) {
            SignalStart(false, L"遇到了不支持的输出音频格式");
            return;
        }
        if (FAILED(renderInit.hr)) {
            SignalStart(false, MakeError(L"无法初始化输出共享流", renderInit.hr));
            return;
        }

        resources.captureEvent.Reset(CreateEventW(nullptr, FALSE, FALSE, nullptr));
        resources.renderEvent.Reset(CreateEventW(nullptr, FALSE, FALSE, nullptr));
        if (!resources.captureEvent || !resources.renderEvent) {
            SignalStart(false, L"无法创建音频事件");
            return;
        }
        result = resources.captureClient->SetEventHandle(resources.captureEvent.Get());
        if (FAILED(result)) {
            SignalStart(false, MakeError(L"无法设置麦克风事件", result));
            return;
        }
        result = resources.renderClient->SetEventHandle(resources.renderEvent.Get());
        if (FAILED(result)) {
            SignalStart(false, MakeError(L"无法设置输出事件", result));
            return;
        }
        result = resources.captureClient->GetService(
            __uuidof(IAudioCaptureClient), resources.capture.AddressOf());
        if (FAILED(result)) {
            SignalStart(false, MakeError(L"无法获取采集服务", result));
            return;
        }
        result = resources.renderClient->GetService(
            __uuidof(IAudioRenderClient), resources.render.AddressOf());
        if (FAILED(result)) {
            SignalStart(false, MakeError(L"无法获取播放服务", result));
            return;
        }

        UINT32 renderBufferFrames = 0;
        result = resources.renderClient->GetBufferSize(&renderBufferFrames);
        if (FAILED(result) || renderBufferFrames == 0) {
            SignalStart(false, MakeError(L"无法读取输出缓冲", result));
            return;
        }

        BYTE* renderData = nullptr;
        result = resources.render->GetBuffer(renderBufferFrames, &renderData);
        if (FAILED(result)) {
            SignalStart(false, MakeError(L"无法预填输出缓冲", result));
            return;
        }
        result = resources.render->ReleaseBuffer(renderBufferFrames, AUDCLNT_BUFFERFLAGS_SILENT);
        if (FAILED(result)) {
            SignalStart(false, MakeError(L"无法提交输出缓冲", result));
            return;
        }

        const size_t targetFrames = std::max({
            static_cast<size_t>(renderInit.pcmFormat.sampleRate) * 5 / 1000,
            static_cast<size_t>(captureInit.periodFrames),
            static_cast<size_t>(renderInit.periodFrames)});
        AudioPipeline pipeline;
        pipeline.Configure(
            captureInit.pcmFormat,
            renderInit.pcmFormat,
            targetFrames,
            volume.load(std::memory_order_relaxed));
        pipeline.SetNoiseGateThresholdDb(
            static_cast<float>(noiseGateThresholdDb.load(std::memory_order_relaxed)));

        auto pumpCapture = [&]() -> HRESULT {
            UINT32 packetFrames = 0;
            HRESULT captureResult = resources.capture->GetNextPacketSize(&packetFrames);
            while (SUCCEEDED(captureResult) && packetFrames > 0) {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                captureResult = resources.capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
                if (FAILED(captureResult)) {
                    break;
                }
                if (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) {
                    pipeline.OnCaptureDiscontinuity();
                }
                const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
                pipeline.PushCapture(data, frames, silent);
                captureResult = resources.capture->ReleaseBuffer(frames);
                if (FAILED(captureResult)) {
                    break;
                }
                captureResult = resources.capture->GetNextPacketSize(&packetFrames);
            }
            return captureResult;
        };

        auto pumpRender = [&]() -> HRESULT {
            UINT32 padding = 0;
            HRESULT renderResult = resources.renderClient->GetCurrentPadding(&padding);
            if (FAILED(renderResult) || padding >= renderBufferFrames) {
                return renderResult;
            }
            const UINT32 frames = renderBufferFrames - padding;
            renderResult = resources.render->GetBuffer(frames, &renderData);
            if (FAILED(renderResult)) {
                return renderResult;
            }
            pipeline.SetNoiseGateThresholdDb(
                static_cast<float>(noiseGateThresholdDb.load(std::memory_order_relaxed)));
            float postGatePeak = 0.0f;
            const size_t read = pipeline.PullRender(
                renderData,
                frames,
                volume.load(std::memory_order_relaxed),
                noiseGate.load(std::memory_order_relaxed),
                &postGatePeak);
            if (postGatePeak > 0.0f) {
                RecordPeak(postGatePeak);
            }
            return resources.render->ReleaseBuffer(frames, read == 0 ? AUDCLNT_BUFFERFLAGS_SILENT : 0);
        };

        result = resources.renderClient->Start();
        if (FAILED(result)) {
            SignalStart(false, MakeError(L"无法启动输出", result));
            return;
        }
        resources.renderStarted = true;
        result = resources.captureClient->Start();
        if (FAILED(result)) {
            SignalStart(false, MakeError(L"无法启动麦克风", result));
            return;
        }
        resources.captureStarted = true;

        AttachMicHealthWatcher(resources);

        DWORD taskIndex = 0;
        resources.mmcss = AvSetMmThreadCharacteristicsW(L"Pro Audio", &taskIndex);
        const double periodMs = (renderInit.periodFrames > 0 && renderInit.pcmFormat.sampleRate > 0)
            ? (1000.0 * renderInit.periodFrames / renderInit.pcmFormat.sampleRate)
            : 0.0;
        streamPeriodMs.store(periodMs, std::memory_order_relaxed);
        streamRawCapture.store(captureInit.rawMode, std::memory_order_relaxed);
        running.store(true, std::memory_order_relaxed);
        const std::wstring runningMessage = FormatRunningStatus(
            renderInit.periodFrames, renderInit.pcmFormat.sampleRate, captureInit.rawMode);
        SignalStart(true, runningMessage);

        HANDLE events[] = {stopEvent.Get(), resources.captureEvent.Get(), resources.renderEvent.Get()};
        std::wstring runtimeError;
        for (;;) {
            const DWORD wait = WaitForMultipleObjects(3, events, FALSE, INFINITE);
            if (wait == WAIT_OBJECT_0) {
                break;
            }
            if (wait == WAIT_OBJECT_0 + 1 || wait == WAIT_OBJECT_0 + 2) {
                result = pumpCapture();
                if (SUCCEEDED(result)) {
                    result = pumpRender();
                }
                if (FAILED(result)) {
                    runtimeError = MakeError(L"音频设备已断开或流已失效", result);
                    break;
                }
                continue;
            }
            runtimeError = L"音频等待失败";
            break;
        }

        running.store(false, std::memory_order_relaxed);
        if (!runtimeError.empty()) {
            Notify(AudioState::Error, runtimeError);
        }
    }
};

AudioEngine::AudioEngine() : impl_(new Impl) {
}

AudioEngine::~AudioEngine() {
    delete impl_;
}

bool AudioEngine::ListInputs(std::vector<InputDevice>& devices, std::wstring& error) {
    return impl_->ListInputs(devices, error);
}

bool AudioEngine::Start(
    const std::wstring& inputId,
    AudioEventCallback callback,
    void* context,
    std::wstring& statusOrError) {
    return impl_->Start(inputId, callback, context, statusOrError);
}

void AudioEngine::Stop() noexcept {
    impl_->Stop();
}

void AudioEngine::SetVolume(float normalized) noexcept {
    impl_->volume.store(std::clamp(normalized, 0.0f, 8.0f), std::memory_order_relaxed);
}

void AudioEngine::SetNoiseGateEnabled(bool enabled) noexcept {
    impl_->noiseGate.store(enabled, std::memory_order_relaxed);
}

void AudioEngine::SetNoiseGateThresholdDb(int openDb) noexcept {
    impl_->noiseGateThresholdDb.store(std::clamp(openDb, -60, -24), std::memory_order_relaxed);
}

float AudioEngine::TakeInputPeak() noexcept {
    return impl_->inputPeak.exchange(0.0f, std::memory_order_relaxed);
}

MicHealth AudioEngine::GetMicHealth() const noexcept {
    return MicHealth{
        impl_->micVolumePercent.load(std::memory_order_relaxed),
        impl_->micMuted.load(std::memory_order_relaxed),
    };
}

StreamInfo AudioEngine::GetStreamInfo() const noexcept {
    return StreamInfo{
        impl_->streamPeriodMs.load(std::memory_order_relaxed),
        impl_->streamRawCapture.load(std::memory_order_relaxed),
    };
}
