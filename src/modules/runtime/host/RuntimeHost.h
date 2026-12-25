#pragma once

#include "../../../platform/windows/PortableEnvironment.h"
#include "../launch/RomLaunch.h"
#include "../loading/RuntimeProbe.h"
#include "RuntimeDebugEnvironment.h"
#include "RuntimeHostTypes.h"
#include "RuntimeStartupStatus.h"
#include <functional>
#include "RuntimeRunEvidence.h"
#include "../sessions/SwitchHistory.h"

#include "RuntimeFrames.h"
#include "DisplayPresenter.h"
#include "DndTopperMotor.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace kiki::native {

class SystemSession;
struct SystemLaunch;

// One Run ROM request. Never persist these ticks or use them for play time.
struct RuntimeLaunchPreflight {
    std::uint64_t requestedAt = 0;
    std::uint64_t queuedAt = 0;
    RuntimeProbe probe;
};

RuntimeProbe probeRuntime(const PortablePaths &paths,
                          const std::wstring &requestedPath = {},
                          const std::wstring &vpxExecutable = {},
                          bool deepValidate = true);

/* The "GAME/VERSION" machine-profile ids compiled into the runtime DLL at
 * `runtimePath`, read without starting a session. Loads and unloads the
 * library like the deep probe; a runtime that is already running only gains
 * a reference for the duration of the call. */
bool probeRuntimeMachineProfileIds(const std::wstring &runtimePath,
                                   std::vector<std::wstring> *profileIds,
                                   std::wstring *error);

// A snapshot owns its strings after the selected runtime has been unloaded.
using MachineProfiles = rom_launch::ProfileInventory;
bool probeRuntimeProfiles(const std::wstring &runtimePath, MachineProfiles *profiles,
                          std::wstring *error);
std::shared_ptr<const MachineProfiles> runtimeMachineProfiles(const std::wstring &runtimePath);

class WasapiAudioSink {
public:
    WasapiAudioSink() = default;
    ~WasapiAudioSink();

    WasapiAudioSink(const WasapiAudioSink &) = delete;
    WasapiAudioSink &operator=(const WasapiAudioSink &) = delete;


    bool start(engine::Engine& engine, SessionLog* log, std::wstring* error);
    using PcmReader = std::function<size_t(int16_t *, size_t)>;
    bool start(uint32_t sampleRate, uint32_t channels, PcmReader reader, SessionLog *log, std::wstring *error);
    void stop();
    bool running() const { return running_.load(); }
    bool starting() const { return starting_.load(); }

private:
    void run();

    PcmReader reader_;
    uint32_t sampleRate_ = 0, channels_ = 0;
    SessionLog *log_ = nullptr;
    HANDLE stopEvent_ = nullptr;
    std::thread thread_;
    std::atomic<bool> running_{false}, starting_{false};
};

class RuntimeHost {
public:
    RuntimeHost();
    ~RuntimeHost();

    RuntimeHost(const RuntimeHost &) = delete;
    RuntimeHost &operator=(const RuntimeHost &) = delete;

    bool start(const PortablePaths &paths, const LaunchSettings &settings,
               SessionLog *log, std::wstring *error,
               const std::string &playerUuid = {},
               const std::string &playerName = {},
               const std::string &playerAvatar = {},
               const std::string &playerColor = {},
               const RuntimeLaunchPreflight &preflight = RuntimeLaunchPreflight{});
    bool startSystem(const SystemLaunch &, SessionLog *, std::wstring *, const std::wstring &runtimeOptions = {});
    bool canPause() const { return pauseCall_ != nullptr; }
    bool paused() const { return paused_; }
    bool setPaused(bool paused);
    bool checkpointsAvailable() const {
        int32_t supported = 0;
        return runtime_ && api_.getCheckpointSupport && !api_.getCheckpointSupport(runtime_, &supported) && supported;
    }
    bool hostsSpike() const { return runtime_ != nullptr; }
    bool scenarioEvidenceAvailable() const { return hostsSpike(); }
    bool qrScanAvailable() const { return runtime_ && api_.queueQrScan; }
    void stop();
    bool running() const;
    bool stopPending() const { return stopPending_; }
    bool stopFailed() const { return stopFailed_; }
    bool audioStarting() const { return audio_.starting(); }
    bool audioReady() const { return audio_.running(); }
    // True while this host runs an external system session.
    bool hostsSystem() const { return system_ != nullptr; }
    // Presentation/provider selection only; the observer refreshes this cache.
    // Causal operations must still validate through running()/their runtime API.
    bool observedRunning() const;
    startup::Banner startupBanner() const {
        if (!showStartupMessages_.load()) return startup::Banner::Hidden;
        const auto banner = startupBanner_.load();
        if (banner != startup::Banner::Initializing) return banner;
        const auto sampled = startupSampleMs_.load();
        return startup::current(banner, sampled, GetTickCount64());
    }
    void setShowStartupMessages(bool show) { showStartupMessages_ = show; }
    switch_history::Batch switchHistoryAfter(std::uint64_t after) const;
    std::uint64_t sessionId() const { return sessionId_; }
    // Capture the diagnostic and failure result from the same observation before stop.
    std::wstring stateText(bool *failed = nullptr) const;
    std::wstring runtimePath() const { return runtimePath_; }
    std::wstring profileId() const { return profileId_; }
    int chestEndpoint() const { return chestEndpoint_.load(); }
    bool hasFittedTopper() const { return topperFitted_; }
    bool setSwitch(const std::wstring &manualId, bool closed,
                   std::wstring *error);
    bool motionFeedback(uint32_t axis, double position, bool sensor, std::wstring *error);
    bool queueQrScan(const std::string &payload,
                     std::wstring *error = nullptr);
    bool playerIdentityUpdateAvailable() const;
    /* Replaces the Insider Connected player the running game sees; takes
     * effect at the next IC request. False with an explanation when no ROM
     * runs or the loaded runtime predates live identity changes. */
    bool setPlayerIdentity(const std::string &playerUuid,
                           const std::string &playerName,
                           std::wstring *error = nullptr,
                           const std::string &playerAvatar = {},
                           const std::string &playerColor = {});
    bool switchStates(std::vector<RuntimeSwitchState> *states,
                      std::wstring *error = nullptr) const;
    bool lampStates(std::vector<RuntimeLampState> *states,
                    std::wstring *error = nullptr);
    bool deviceStates(RuntimeDeviceSnapshot *snapshot,
                      std::wstring *error = nullptr) const;
    // Thread-safe cache read. Renews a short sampling demand; null means the
    // first observation is pending or the observer has stopped. No runtime API
    // is called on this path. Causal checks still use deviceStates directly.
    std::shared_ptr<const RuntimeObservedDeviceSnapshot> observedDeviceStates() const;
    void serviceOutputChanges();
    bool outputLevelsAvailable() const;
    // Same indexed output levels used by the plugin. No runtime calls from paint.
    bool copyLampLevels(std::array<std::uint8_t, 1024> &levels) const {
        std::lock_guard lock(outputChangeMutex_);
        if (!outputLevelsValid_ || outputAcquisitionFailed_) return false;
        levels = lampValues_;
        return true;
    }
    struct ExpressionStrips {
        std::array<std::uint8_t, 120> speakers{};
        std::array<std::uint8_t, 432> cabinet{};
        bool speakersLive = false, cabinetLive = false, unsupported = false;
    };
    ExpressionStrips expressionStrips();
    std::uint64_t outputChangeCursor() const;
    std::vector<RuntimeOutputChange> outputChangesAfter(
        std::uint64_t sequence) const;
    bool readOutputChangesAfter(std::uint64_t sequence,
        std::vector<RuntimeOutputChange> *changes, std::wstring *error) const;
    std::uint64_t displayTextCursor() const;
    std::vector<RuntimeDisplayTextSnapshot> displayTextAfter(
        std::uint64_t sequence) const;
    bool startDiagnostics(RuntimeStartDiagnostics *diagnostics,
                          std::wstring *error = nullptr) const;
    bool scenarioHealth(RuntimeScenarioHealth *health,
                        std::wstring *error = nullptr) const;
    bool profileProbe(const std::wstring &tag, RuntimeProfileProbe *probe,
                      std::wstring *error = nullptr) const;
    bool switchDiagnosticsAvailable(const std::wstring &manualId,
                                    std::wstring *error = nullptr) const;
    bool pollPrimaryDisplay();
    using DisplayTarget = std::function<bool(const DisplaySnapshot &, const RuntimeDisplayRates &,
                                             startup::Banner)>;
    bool bindDisplay(bool secondary, DisplayTarget draw);
    void detachDisplay(bool secondary) { presenter_.detach(secondary); }
    bool presenting(bool secondary) const { return presenter_.active(secondary); }
    std::shared_ptr<const DisplaySnapshot> displaySnapshot() const;
    std::vector<std::shared_ptr<const DisplaySnapshot>> displaySnapshots() const;
    /* A title's second physical display (Star Wars LE 2017's playfield LCD,
     * Stranger Things' projector), when the runtime reports two. Null when the
     * machine has one screen. */
    std::shared_ptr<const DisplaySnapshot> secondaryDisplaySnapshot() const;
    RuntimeDisplayRates displayRates() const;
    void noteDisplayPainted(uint64_t sequence);
    bool guestSystemAvailable() const;
    bool insiderConnectedEventsAvailable() const { return api_.readIcEvents; }
    bool guestThreads(std::vector<RuntimeGuestThread> *threads,
                      std::wstring *error = nullptr) const;
    bool guestMemoryRegions(std::vector<RuntimeGuestMemoryRegion> *regions,
                            std::uint64_t *topologyGeneration,
                            std::wstring *error = nullptr) const;
    bool readGuestMemory(std::uint64_t address, std::size_t length,
                         std::vector<std::uint8_t> *bytes,
                         std::wstring *error = nullptr) const;
    bool compareAndWriteGuestMemory(
        std::uint64_t address, const std::vector<std::uint8_t> &expected,
        const std::vector<std::uint8_t> &replacement,
        std::uint64_t expectedTopologyGeneration,
        bool allowProtectionOverride,
        std::uint64_t *observedTopologyGeneration,
        std::wstring *error = nullptr);
    bool saveCheckpoint(const std::wstring &name,
                        std::wstring *error = nullptr);
    bool restoreCheckpoint(const std::wstring &name,
                           std::wstring *error = nullptr);
    bool dropCheckpoint(const std::wstring &name,
                        std::wstring *error = nullptr);
    std::vector<std::wstring> checkpointNames() const;
    bool insiderConnectedEvents(
        std::uint64_t afterSequence, std::vector<RuntimeIcEvent> *events,
        std::uint64_t *latestSequence,
        std::uint64_t *droppedBeforeSequence,
        std::wstring *error = nullptr) const;

private:
    static uint64_t nextSessionId();
    bool loadLibrary(const PortablePaths &paths,
                     const std::wstring &requestedPath, const RuntimeProbe &probe,
                     std::wstring *error);
    bool acquireStateLease(const std::wstring &sysrootPath,
                           const std::wstring &statePath, std::wstring *error);
    void releaseStateLease();
    std::wstring runtimeError(int32_t status) const;
    void sampleDisplayRates();
    bool acquirePrimaryDisplayFrame();
    bool acquireSecondaryDisplayFrame();
    bool startOutputAcquisition(std::wstring *error);
    void stopOutputAcquisition();
    void acquireElectricalOutputs();
    void acquireDisplayText();
    void startDisplayAcquisition();
    void stopDisplayAcquisition();
    void writeRunDiagnosticsSnapshot(const char *reason);

    friend struct RuntimeDisplayLifecycleTestAccess;
    friend struct RuntimeOutputHistoryTestAccess;
    void resetOutputSampling();
    void serviceOutputLevels();
    bool ownsEnvironment_ = false;
    std::unique_ptr<SystemSession> system_;

    std::unique_ptr<engine::Engine> engine_;
    using PauseCall = decltype(&kiki_host_set_paused);
    PauseCall pauseCall_ = nullptr;
    std::atomic<bool> paused_{false};
    DndTopperMotor chest_;
    std::atomic<int> chestEndpoint_{-1};
    bool chestEnabled_ = false;
    int chestApplied_ = -2;
    void serviceChest();
    RuntimeApi api_{};
    kiki_host_session *session_ = nullptr;
    RuntimeDevice *runtime_ = nullptr; // Session used by optional diagnostics.
    std::wstring runtimePath_;
    std::wstring profileId_;
    std::wstring statePath_;
    RuntimeRunEvidence runEvidence_;
    std::shared_ptr<class StartupTiming> startupTiming_;
    std::uint64_t runRomRequestedAt_ = 0;
    bool diagnosticsWritten_ = false;
    HANDLE stateLease_ = INVALID_HANDLE_VALUE;
    WasapiAudioSink audio_;
    bool stopPending_ = false, stopFailed_ = false;
    SessionLog *log_ = nullptr;
    mutable std::mutex displayMutex_;
    std::shared_ptr<const DisplaySnapshot> display_;
    DisplayBuffers rawDisplay_;
    std::shared_ptr<const DisplaySnapshot> secondaryDisplay_;
    DisplayBuffers rawSecondaryDisplay_;
    DisplayPresenter presenter_;
    std::array<std::uint8_t, 1024> lampValues_{};
    bool topperFitted_ = false;
    std::array<std::uint8_t, 1024> giValues_{};
    std::uint64_t outputLevelsSequence_ = UINT64_MAX;
    std::uint32_t outputActiveFades_ = 0;
    bool outputLevelsValid_ = false;
    std::map<std::pair<std::wstring, std::wstring>, std::wstring> outputNames_;
    std::mutex outputAcquisitionMutex_;
    std::thread outputThread_;
    std::thread deviceSnapshotThread_;
    std::atomic<bool> stripsRequested_{false};
    ExpressionStrips strips_;
    mutable std::atomic<std::uint64_t> deviceSnapshotRequestedUntil_{0};
    mutable std::mutex deviceSnapshotMutex_;
    std::shared_ptr<const RuntimeObservedDeviceSnapshot> observedDevices_;
    HANDLE outputStopEvent_ = nullptr;
    HANDLE outputTimer_ = nullptr;
    bool outputAcquisitionFailed_ = false;
    mutable std::mutex outputChangeMutex_;
    switch_history::Buffer switchHistory_;
    std::deque<RuntimeOutputChange> outputChanges_;
    std::uint64_t latestOutputChangeSequence_ = 0;
    mutable std::mutex displayTextMutex_;
    std::mutex displayTextAcquisitionMutex_;
    std::deque<RuntimeDisplayTextSnapshot> displayTextHistory_;
    std::uint64_t latestDisplayTextSequence_ = 0;
    DisplayMeter meter_;
    std::uint64_t observedDisplaySequence_ = 0;
    std::thread displayThread_;
    std::atomic_bool displayAcquisitionRunning_{false};
    std::atomic_bool observedRunning_{false};
    std::atomic<std::uint64_t> startupSampleMs_{0};
    std::atomic<startup::Banner> startupBanner_{startup::Banner::Hidden};
    std::atomic<bool> showStartupMessages_{true};
    startup::Banner observedStartupBanner_ = startup::Banner::Hidden;
    std::uint64_t sessionId_ = 0;
    std::map<std::wstring, kiki_runtime_checkpoint_t *> checkpoints_;
    rom_launch::RuntimeOptionsEnvironment runtimeOptionsEnvironment_;
};

}  // namespace kiki::native
