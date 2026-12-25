#include "RuntimeHost.h"
#include "StartupTiming.h"
#include "SystemSession.h"

#include <exception>

namespace kiki::native {

// Older SDKs expose only the original lamp inventory. Direct strips are
// independent of that inventory and must never be indexed by manual lamp ID.
template<class Api, size_t N>
static int32_t sampleStrip(const Api &api, RuntimeDevice *runtime, unsigned chain,
                        std::array<std::uint8_t, N> &levels) {
    if constexpr (requires { api.readBridgeStrip; }) {
        kiki_bridge_strip_t info{};
        info.struct_size = sizeof(info);
        std::array<uint16_t, KIKI_BRIDGE_STRIP_CHANNELS> raw;
        if (!api.readBridgeStrip) return KIKI_STATUS_UNSUPPORTED_GUEST;
        const auto status = api.readBridgeStrip(runtime, chain, raw.data(), raw.size(), &info);
        if (status != KIKI_STATUS_OK) return status;
        if (info.mode != KIKI_BRIDGE_STRIP_LOCAL || info.channel_count != N)
            return KIKI_STATUS_INVALID_STATE;
        for (size_t i = 0; i < N; ++i) levels[i] = static_cast<std::uint8_t>(raw[i] >> 8);
        return KIKI_STATUS_OK;
    }
    return KIKI_STATUS_UNSUPPORTED_GUEST;
}

RuntimeHost::ExpressionStrips RuntimeHost::expressionStrips() {
    std::lock_guard lock(deviceSnapshotMutex_);
    if (!strips_.unsupported) stripsRequested_ = true;
    return strips_;
}

bool RuntimeHost::startOutputAcquisition(std::wstring *error) {
    stopOutputAcquisition();
    if (!running()) {
        if (error) *error = L"Electrical observations require a running ROM.";
        return false;
    }
    observedRunning_ = true;
    startupBanner_ = startup::Banner::Unknown;
    // A normal Windows timer can coalesce a 1 ms request to about 16 ms.
    // Require the high-resolution timer instead of silently degrading capture.
    constexpr DWORD highResolution = 0x00000002;
    outputTimer_ = CreateWaitableTimerExW(nullptr, nullptr, highResolution,
                                         TIMER_ALL_ACCESS);
    DWORD setupError = outputTimer_ ? ERROR_SUCCESS : GetLastError();
    LARGE_INTEGER firstWake{};
    firstWake.QuadPart = -10000; // Relative 1 ms, in 100 ns units.
    if (!setupError) {
        outputStopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!outputStopEvent_) setupError = GetLastError();
        else if (!SetWaitableTimer(outputTimer_, &firstWake, 1,
                                   nullptr, nullptr, FALSE))
            setupError = GetLastError();
    }
    if (setupError) {
        if (error) *error = L"Cannot start the high-resolution electrical observer: " +
                            windowsError(setupError);
        stopOutputAcquisition();
        std::lock_guard lock(outputChangeMutex_);
        outputAcquisitionFailed_ = true;
        return false;
    }
    try {
        outputThread_ = std::thread([this] {
            const HANDLE waits[] = {outputStopEvent_, outputTimer_};
            for (;;) {
                const DWORD wake = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
                if (wake == WAIT_OBJECT_0) break;
                if (wake != WAIT_OBJECT_0 + 1) {
                    std::lock_guard lock(outputChangeMutex_);
                    outputAcquisitionFailed_ = true;
                    break;
                }
                try {
                    std::lock_guard acquisitionLock(outputAcquisitionMutex_);
                    acquireElectricalOutputs();
                } catch (const std::exception &) {
                    std::lock_guard lock(outputChangeMutex_);
                    outputAcquisitionFailed_ = true;
                    break;
                }
            }
        });
        // Metadata snapshots can wait on the runtime and format hundreds of
        // rows. Keep that work separate from the 1 ms electrical observer so
        // opening a diagnostics view cannot lose short output transitions.
        deviceSnapshotThread_ = std::thread([this] {
            startup::StartupWindow startupWindow;
            while (WaitForSingleObject(outputStopEvent_, 50) == WAIT_TIMEOUT) {
                try {
                    observedRunning_ = running();
                    kiki_runtime_startup_status_t s{};
                    s.struct_size = sizeof(s);
                    const auto started = GetTickCount64();
                    const int32_t result = observedRunning_.load()
                        ? engine_->api().spike_startup_status(session_, &s, sizeof(s))
                        : KIKI_HOST_WRONG_STATE;
                    const auto next = startupWindow.update(result, s, started);
                    if (result != KIKI_HOST_BUSY) {
                        startupSampleMs_ = startupWindow.sampledAt;
                        startupBanner_ = next;
                    }
                    if (startupTiming_ && startupTiming_->active() && observedRunning_.load()) {
                        startupTiming_->status(result, s);
                        kiki_runtime_start_diagnostics_t d{};
                        d.struct_size = sizeof(d);
                        const int rc = api_.getStartDiagnostics ? api_.getStartDiagnostics(runtime_, &d) : -1;
                        startupTiming_->sample(rc, d, displaySnapshot().get());
                    }
                    acquireDisplayText();
                    if (stripsRequested_.exchange(false)) {
                        ExpressionStrips nextStrips;
                        const auto status = sampleStrip(api_, runtime_, 0, nextStrips.speakers);
                        nextStrips.unsupported = status == KIKI_STATUS_UNSUPPORTED_GUEST;
                        nextStrips.speakersLive = status == KIKI_STATUS_OK;
                        nextStrips.cabinetLive = !nextStrips.unsupported &&
                            sampleStrip(api_, runtime_, 2, nextStrips.cabinet) == KIKI_STATUS_OK;
                        std::lock_guard lock(deviceSnapshotMutex_);
                        strips_ = nextStrips;
                    }
                    if (GetTickCount64() >= deviceSnapshotRequestedUntil_.load()) continue;
                    auto sample = std::make_shared<RuntimeObservedDeviceSnapshot>();
                    sample->profile = profileId_;
                    sample->sessionId = sessionId_;
                    sample->connected = deviceStates(&sample->devices, &sample->error);
                    sample->switchesAvailable = sample->connected &&
                        switchStates(&sample->switches, &sample->switchError);
                    sample->status = stateText();
                    sample->sampledAt = GetTickCount64();
                    std::lock_guard lock(deviceSnapshotMutex_);
                    observedDevices_ = std::move(sample);
                } catch (const std::exception &) {
                    // Leave the previous complete sample intact. The next
                    // demand retries; electrical event capture is independent.
                }
            }
        });
    } catch (const std::exception &) {
        if (error) *error = L"Cannot create the electrical observation thread.";
        stopOutputAcquisition();
        std::lock_guard lock(outputChangeMutex_);
        outputAcquisitionFailed_ = true;
        return false;
    }
    if (error) error->clear();
    return true;
}

void RuntimeHost::stopOutputAcquisition() {
    if (outputStopEvent_) SetEvent(outputStopEvent_);
    if (outputThread_.joinable()) outputThread_.join();
    if (deviceSnapshotThread_.joinable()) deviceSnapshotThread_.join();
    startupBanner_ = startup::Banner::Hidden;
    deviceSnapshotRequestedUntil_ = 0;
    {
        std::lock_guard lock(deviceSnapshotMutex_);
        observedDevices_.reset();
        stripsRequested_ = false;
        strips_ = {};
    }
    if (outputTimer_) {
        CancelWaitableTimer(outputTimer_);
        CloseHandle(outputTimer_);
    }
    if (outputStopEvent_) CloseHandle(outputStopEvent_);
    outputTimer_ = nullptr;
    outputStopEvent_ = nullptr;
}

std::shared_ptr<const RuntimeObservedDeviceSnapshot> RuntimeHost::observedDeviceStates() const {
    if (system_) return system_->observation();
    deviceSnapshotRequestedUntil_.store(GetTickCount64() + 500);
    std::lock_guard lock(deviceSnapshotMutex_);
    return observedDevices_;
}

} // namespace kiki::native
