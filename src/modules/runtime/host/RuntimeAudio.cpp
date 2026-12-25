#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeHostDetail.h"

#include "../launch/RomLaunch.h"
#include "../loading/RuntimeInstallation.h"
#include "../checkpoints/CheckpointName.h"

#include <audioclient.h>
#include <bcrypt.h>
#include <mmdeviceapi.h>
#include <objbase.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cwctype>
#include <cstring>
#include <filesystem>
#include <memory>
#include <set>

namespace kiki::native {

using namespace detail;

namespace {

template <typename Interface>
void release(Interface *value) {
    if (value) value->Release();
}

std::wstring hresultText(HRESULT result) {
    return windowsError(static_cast<DWORD>(result));
}

}  // namespace

WasapiAudioSink::~WasapiAudioSink() {
    stop();
}


bool WasapiAudioSink::start(engine::Engine& host, SessionLog* log, std::wstring* error) {
    stop();
    const auto session = host.session();
    auto format = engine::record<kiki_host_audio>();
    if (host.api().get_audio_format(session, &format) || format.format != KIKI_HOST_S16_LE ||
        !format.sample_rate || !format.channels || format.channels > 2) {
        if (error) *error = L"Unsupported host audio format";
        return false;
    }
    return start(format.sample_rate, format.channels,
        [session, read = host.api().read_audio, channels = format.channels](int16_t* samples, size_t frames) -> size_t {
            auto info = engine::record<kiki_host_audio>();
            if (frames > UINT32_MAX / channels / sizeof(int16_t)) return 0;
            const auto bytes = static_cast<uint32_t>(frames * channels * sizeof(int16_t));
            return !read(session, samples, bytes, &info) && info.channels == channels &&
                info.format == KIKI_HOST_S16_LE ? info.frames : 0;
        }, log, error);
}
bool WasapiAudioSink::start(uint32_t sampleRate, uint32_t channels, PcmReader reader,
                            SessionLog *log, std::wstring *error) {
    stop();
    if (!sampleRate || !channels || !reader) return false;
    sampleRate_ = sampleRate; channels_ = channels; reader_ = std::move(reader);
    stopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stopEvent_) {
        if (error) *error = L"Cannot create the WASAPI stop event.";
        return false;
    }

    log_ = log;
    starting_.store(true);
    try { thread_ = std::thread([this]() { run(); }); }
    catch (...) {
        stop();
        if (error) *error = L"Cannot start the audio worker.";
        return false;
    }
    return true;
}

void WasapiAudioSink::stop() {
    if (stopEvent_) SetEvent(stopEvent_);
    if (thread_.joinable()) thread_.join();
    starting_.store(false);
    running_.store(false);
    if (stopEvent_) CloseHandle(stopEvent_);
    stopEvent_ = nullptr;
    reader_ = {};
    log_ = nullptr;
}

void WasapiAudioSink::run() {
    HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool initialized = SUCCEEDED(result);
    IMMDeviceEnumerator *enumerator = nullptr;
    IMMDevice *device = nullptr;
    IAudioClient *client = nullptr;
    IAudioRenderClient *render = nullptr;
    HANDLE readyEvent = nullptr;
    bool started = false;
    kiki_audio_info_t info{};
    WAVEFORMATEX format{};

    auto fail = [this](const std::wstring &message) {
        if (log_) log_->write(L"[audio] " + message);
    };
    if (FAILED(result) && result != RPC_E_CHANGED_MODE) {
        fail(L"COM initialization failed: " + hresultText(result));
        goto done;
    }
    result = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr,
                              CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                              reinterpret_cast<void **>(&enumerator));
    if (FAILED(result)) {
        fail(L"Cannot create the audio device enumerator: " + hresultText(result));
        goto done;
    }
    result = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
    if (FAILED(result)) {
        fail(L"No default Windows audio output is available: " + hresultText(result));
        goto done;
    }
    result = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                              reinterpret_cast<void **>(&client));
    if (FAILED(result)) {
        fail(L"Cannot activate WASAPI: " + hresultText(result));
        goto done;
    }

    info.sample_rate = sampleRate_;
    info.channels = channels_;
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = static_cast<WORD>(info.channels);
    format.nSamplesPerSec = info.sample_rate;
    format.wBitsPerSample = 16;
    format.nBlockAlign = static_cast<WORD>(format.nChannels * 2);
    format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
    readyEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!readyEvent) {
        fail(L"Cannot create the WASAPI render event.");
        goto done;
    }
    result = client->Initialize(
        AUDCLNT_SHAREMODE_SHARED,
        AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
            AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY,
        1000000, 0, &format, nullptr);
    if (FAILED(result)) {
        fail(L"Cannot initialize WASAPI for runtime PCM: " + hresultText(result));
        goto done;
    }
    result = client->SetEventHandle(readyEvent);
    if (FAILED(result)) {
        fail(L"Cannot attach the WASAPI render event: " + hresultText(result));
        goto done;
    }
    result = client->GetService(__uuidof(IAudioRenderClient),
                                reinterpret_cast<void **>(&render));
    if (FAILED(result)) {
        fail(L"Cannot acquire the WASAPI render service: " + hresultText(result));
        goto done;
    }
    result = client->Start();
    if (FAILED(result)) {
        fail(L"Cannot start Windows audio output: " + hresultText(result));
        goto done;
    }
    started = true;
    running_.store(true);
    starting_.store(false);
    if (log_) log_->write(L"[audio] WASAPI output started");

    {
        HANDLE events[2]{stopEvent_, readyEvent};
        UINT32 capacity = 0;
        client->GetBufferSize(&capacity);
        std::vector<int16_t> samples(static_cast<size_t>(capacity) * info.channels);
        uint64_t submitted = 0, emptyEvents = 0, emptyReads = 0, maxReaderMs = 0;
        bool wasEmpty = true;
        wchar_t flag[2]{};
        const bool debug = log_ && GetEnvironmentVariableW(L"KIKI_LOG_PROGRESS", flag, 2) == 1 && flag[0] == L'1';
        while (WaitForMultipleObjects(2, events, FALSE, 100) != WAIT_OBJECT_0) {
            UINT32 padding = 0;
            if (FAILED(client->GetCurrentPadding(&padding)) || padding >= capacity)
                continue;
            const UINT32 available = capacity - padding;
            const auto readStarted = debug ? GetTickCount64() : 0;
            const size_t frames = std::min<size_t>(reader_(samples.data(), available), available);
            if (debug) {
                if (!padding && !wasEmpty && submitted) ++emptyEvents;
                wasEmpty = padding == 0;
                maxReaderMs = std::max<uint64_t>(maxReaderMs, GetTickCount64() - readStarted);
                if (!frames) ++emptyReads;
            }
            if (!frames) continue;
            BYTE *destination = nullptr;
            if (FAILED(render->GetBuffer(static_cast<UINT32>(frames), &destination)))
                continue;
            std::memcpy(destination, samples.data(),
                        frames * static_cast<size_t>(format.nBlockAlign));
            render->ReleaseBuffer(static_cast<UINT32>(frames), 0);
            if (debug) {
                submitted += frames;
                wasEmpty = false;
            }
        }
        if (debug) log_->write(L"[audio] output_frames=" + std::to_wstring(submitted) +
            L" buffer_empty_events=" + std::to_wstring(emptyEvents) +
            L" source_empty_reads=" + std::to_wstring(emptyReads) +
            L" max_reader_ms=" + std::to_wstring(maxReaderMs));
    }

done:
    if (started) client->Stop();
    if (readyEvent) CloseHandle(readyEvent);
    release(render);
    release(client);
    release(device);
    release(enumerator);
    if (initialized) CoUninitialize();
    running_.store(false);
    starting_.store(false);
}

}  // namespace kiki::native
