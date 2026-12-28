#include "RuntimeSaveUpgrade.h"
#include "modules/game_import/images/CardSupport.h"
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "RuntimeHostDetail.h"
#include "core/GadgetVersion.h"
#include "modules/game_import/archive/rom_set/RomSet.h"
#include "StartupTiming.h"
#include "SystemRetirement.h"
#include "LinkedPlatforms.h"

#include "../launch/RomLaunch.h"
#include "../loading/RuntimeInstallation.h"
#include "../loading/MachineLibraryNames.h"
#include "../checkpoints/CheckpointName.h"
#include "../../diagnostics/logs/LogLocations.h"

#include <audioclient.h>
#include <bcrypt.h>
#include <mmdeviceapi.h>
#include <objbase.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cwctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>

namespace kiki::native {

using namespace detail;

namespace {

// Inspect the actual game, including a compact set whose system is in
// a different file. Leave full validation and execution to the runtime.
const linked::Platform *launchPlatform(const std::wstring &path, bool archive,
                                       const linked::Platform &external) {
    std::array<std::uint8_t, 20> header{};
    if (archive) {
        std::vector<std::uint8_t> bytes;
        std::uint64_t size = 0;
        if (!rom_set::readRomSetMember(path, "game", header.size(), &bytes, &size, nullptr) ||
            bytes.size() != header.size()) return nullptr;
        std::copy(bytes.begin(), bytes.end(), header.begin());
    } else {
        std::ifstream game(std::filesystem::path(extendedLengthPath(path)), std::ios::binary);
        if (!game.read(reinterpret_cast<char *>(header.data()), header.size())) return nullptr;
    }
    if (header[0] != 0x7f || header[1] != 'E' || header[2] != 'L' ||
        header[3] != 'F' || header[5] != 1) return nullptr;
    const auto machine = header[18] | (unsigned(header[19]) << 8);
    if (header[4] == 1 && machine == 40) return linked::find("spike2");
    if (card::extendedElf(header[4], machine)) {
        if (const auto *builtIn = linked::find(card::additional.platform)) return builtIn;
        return &external;
    }
    return nullptr;
}

// Local Test Boot debug logs follow the runtime's state-derived run-archive
// convention: a fresh "<state-parent>\runs\<game>\<version>\<timestamp>"
// directory per session, with latest.txt in the version directory naming the
// newest run. Basic evidence is retained independently of verbose debug logs.
std::wstring createDebugRunDirectory(const LaunchSettings &settings,
                                     const std::wstring &profileId,
                                     SessionLog *log) {
    const std::wstring runsRoot =
        log_locations::localRunsRoot(settings.statePath, profileId);
    if (runsRoot.empty()) return {};
    const std::wstring runDirectory = log_locations::createRunDirectory(runsRoot);
    if (runDirectory.empty()) {
        if (log) log->write(L"[runtime] diagnostic run directory unavailable: " + runsRoot);
        return {};
    }
    std::ofstream latest(
        std::filesystem::path(joinPath(runsRoot, L"latest.txt")),
        std::ios::binary | std::ios::trunc);
    latest << utf8(std::filesystem::path(runDirectory).filename().wstring());
    return runDirectory;
}

}  // namespace

bool RuntimeHost::start(const PortablePaths &paths,
                        const LaunchSettings &requested, SessionLog *log,
                        std::wstring *error,
                        const std::string &playerUuid,
                        const std::string &playerName,
                        const std::string &playerAvatar,
                        const std::string &playerColor,
                        const RuntimeLaunchPreflight &preflight) {
    stop();
    if (stopPending_) {
        if (error) *error = L"Wait for the previous game to finish stopping.";
        return false;
    }
    stopFailed_ = false;
    auto settings = requested;
    if (settings.sysrootPath == settings.gamePath)
        settings.sysrootPath = rom_set::systemPath(settings.gamePath);
    log_ = log;
    const auto hostAt = settings.debugLogs ? GetTickCount64() : 0;
    runRomRequestedAt_ = settings.debugLogs ? preflight.requestedAt : 0;
    setShowStartupMessages(settings.showStartupMessages);

    SternRootInfo rootInfo;
    const bool rootPresent = sternSystemRootPresent(settings.sysrootPath, &rootInfo);
    const bool usesSet = rootInfo.usesSet;
    auto checked = preflight.probe;
    if (usesSet) {
        if (!rootInfo.elfClass) {
            if (error) *error = L"The ROM set has no valid game executable.";
            return false;
        }
        if (!checked.validatedFor(settings.runtimePath))
            checked = probeRuntime(paths, settings.runtimePath);
        if (!checked.ready || !(rootInfo.elfClass == 2 ? checked.extendedRomSets : checked.spike2RomSets)) {
            if (error) *error = L"Update the selected runtime to launch this ROM set. Your saves have not been changed.";
            return false;
        }
    }
    if (!regularFile(settings.gamePath)) {
        if (error) *error = L"Select an existing game executable.";
        return false;
    }
    if (!rootPresent) {
        if (error) *error = L"Select an existing Stern system root.";
        return false;
    }
    if (settings.profileId.empty()) {
        if (error) *error = L"An exact machine profile ID is required.";
        return false;
    }
    if (runtimeRootIsDirectoryLink(settings.sysrootPath)) {
        if (error)
            *error =
                L"Kiki cannot start from this ROM root because it is a Windows directory link (reparse point), not the extracted directory itself. This can happen when an older table workspace links to an extracted image stored somewhere else. The runtime pins real roots so a moved or replaced link cannot redirect game files while they are in use. Move the extracted root into the table's kiki\\images\\<game-version> folder, or select the original extracted root directly.\r\n\r\nLinked ROM root:\r\n" +
                settings.sysrootPath;
        return false;
    }
    if (settings.statePath.empty() || pathsOverlap(extendedLengthPath(settings.sysrootPath),
                                                   extendedLengthPath(settings.statePath))) {
        if (error) *error = L"Writable state must be outside the ROM root.";
        return false;
    }

    const linked::Platform unsupported{};
    const auto *gamePlatform = launchPlatform(settings.gamePath, usesSet, unsupported);
    if (gamePlatform == &unsupported) gamePlatform = nullptr;
    if (!gamePlatform || (usesSet && (rootInfo.elfClass == 2) != gamePlatform->extraOptions)) {
        if (error) *error = L"The game executable uses an unavailable or mismatched platform.";
        return false;
    }
    std::vector<rom_launch::RuntimeOption> dropped;
    settings.runtimeOptions = rom_launch::runtimeOptionsForPlatform(
        settings.runtimeOptions, gamePlatform->name, &dropped);
    // Apply before loading the runtime DLL so its C runtime inherits every
    // arbitrary NAME/NAME=value option. The exact text is also available as
    // KIKI_RUNTIME_OPTIONS for runtime-owned parsing of future flag names.
    ownsEnvironment_ = true;
    rom_launch::applyRuntimeOptionsEnvironment(
        settings.runtimeOptions, &runtimeOptionsEnvironment_);
    // Apply debug switches before loading the runtime DLL so its C runtime
    // snapshots them when the module initializes.
    configureRuntimeDebugEnvironment(settings.debugLogs);
    const auto startedAtMs =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count();
    if (settings.debugLogs) {
        const std::wstring epochMilliseconds = std::to_wstring(startedAtMs);
        _wputenv_s(L"KIKI_RUN_EPOCH_MS", epochMilliseconds.c_str());
        SetEnvironmentVariableW(L"KIKI_RUN_EPOCH_MS",
                                epochMilliseconds.c_str());
    }
    if (!loadLibrary(paths, settings.runtimePath, checked, error)) {
        stop();
        return false;
    }


    const std::wstring canonicalProfileId = settings.profileId;
    const uint32_t profilePlatform = gamePlatform->id;
    const auto requestedId = utf8(canonicalProfileId);
    auto machine = engine::record<kiki_host_profile>();
    if (engine_->api().find_profile(nullptr, requestedId.c_str(), &machine) != KIKI_HOST_OK ||
        gamePlatform->name != machine.system_id ||
        !(machine.formats & (usesSet ? KIKI_HOST_ROM_SET : KIKI_HOST_EXTRACTED))) {
        if (error) *error = L"The selected machine or image format is unavailable.";
        stop();
        return false;
    }
    // Profiled launches may touch player data only after unique admission.
    std::wstring progressNotice;
    if (!std::filesystem::exists(settings.statePath) &&
        !prepareGameStateForLaunch(settings.sysrootPath, settings.statePath, canonicalProfileId, error, &progressNotice)) {
        stop();
        return false;
    }
    if (log_ && !progressNotice.empty()) log_->write(L"[runtime] " + progressNotice);
    // The library owns upgrade review before launching. Do not recursively
    // compare/hash saved progress again inside the runtime host.
    if (!acquireStateLease(settings.sysrootPath, settings.statePath, error)) {
        stop();
        return false;
    }
#ifndef KIKI_LOCAL_ROM_ONLY
    if (!configureSharedPlayerStore(settings.statePath,
            joinPath(paths.configDirectory, L"insider-connected-players.json"), error)) {
        if (requiresProgressReview(canonicalProfileId)) {
            stop();
            return false;
        }
        if (log_) log_->write(L"[runtime] Shared player store unavailable; keeping existing game data: " +
            (error ? *error : std::wstring()));
        if (error) error->clear();
    }
    // The offline Insider Connected server serves avatars from
    // <state>/local_ic/avatars/; refresh the embedded gallery there every
    // session. A failure only costs the avatar, never the launch.
    {
        unsigned written = 0;
        std::wstring avatarFailure;
        if (!provisionInsiderAvatars(GetModuleHandleW(nullptr),
                                     settings.statePath, &written,
                                     &avatarFailure)) {
            if (log_)
                log_->write(L"[runtime] Insider avatar gallery unavailable: " +
                            avatarFailure);
        } else if (written && log_) {
            log_->write(L"[runtime] Insider avatar gallery written: " +
                        std::to_wstring(written) + L" file(s)");
        }
        // The same server reads the active player's avatar and badge color
        // from local_ic/player_profile.conf at every login.
        std::wstring profileFailure;
        if (!writeInsiderPlayerProfile(
                settings.statePath, playerUuid, playerName, playerAvatar,
                playerColor, &profileFailure) && log_)
            log_->write(L"[runtime] Insider player profile not written: " +
                        profileFailure);
    }
#else
    (void)playerUuid; (void)playerName; (void)playerAvatar; (void)playerColor;
#endif
    statePath_ = settings.statePath;
    const auto &runtimeOptions = settings.runtimeOptions;
    if (log_) {
        for (const auto option : dropped)
            log_->write(L"[runtime] " + std::wstring(rom_launch::runtimeOptionLabel(option)) +
                        L" is unavailable for this game. Starting without it.");
    }
    // The VPX plugin keys a state to the canonical profile's installation
    // id, so stamp the state with that id, not the image-derived one. A
    // state the plugin would not adopt only costs a log line here; Gadget
    // never refuses to start over the marker.
    {
        std::wstring markerNote;
        if (!ensureStateIdentityMarker(settings.statePath, canonicalProfileId,
                                       &markerNote) && log_)
            log_->write(L"[runtime] state identity marker: " + markerNote);
    }

    // The runtime opens and validates the executable. Do not read it again here
    // just to supply a redundant host digest or diagnostic provenance.
    const std::string game = utf8(settings.gamePath);
    const std::string sysroot = utf8(settings.sysrootPath);
    const std::string state = utf8(settings.statePath);
    const std::string profile = utf8(canonicalProfileId);
    const std::string openH264 = utf8(settings.openH264Path);
    std::string runDirectory;
    {
        runEvidence_.directory =
            createDebugRunDirectory(settings, canonicalProfileId, log_);
        runEvidence_.startedAtMs = startedAtMs;
        runDirectory = utf8(runEvidence_.directory);
        std::wstring evidenceError;
        if (!runEvidence_.directory.empty() &&
            !prepareRuntimeRunEvidence(
                runEvidence_.directory, settings, canonicalProfileId,
                profilePlatform, startedAtMs, &evidenceError) &&
            log_) {
            log_->write(L"[runtime] run evidence metadata unavailable: " +
                        evidenceError);
        }
        if (!runEvidence_.directory.empty()) {
            std::ofstream identity(std::filesystem::path(runEvidence_.directory) / L"host-session.txt",
                                   std::ios::binary);
            identity << "format=1\nhost=gadget\npid=" << GetCurrentProcessId()
                     << "\nstarted_at_ms=" << startedAtMs
                     << "\nprofile=" << profile << "\ngame_sha256=not_computed_at_launch\n";
#ifdef KIKI_GADGET_VERSION
            identity << "gadget_version=" << KIKI_GADGET_VERSION << '\n';
#endif
            identity << "runtime_path=" << utf8(runtimePath_)
                     << "\nruntime_sha256=not_computed_at_launch\n";
            std::array<wchar_t, 32768> executable{};
            const DWORD executableLength = GetModuleFileNameW(nullptr, executable.data(),
                                                               static_cast<DWORD>(executable.size()));
            if (executableLength && executableLength < executable.size())
                identity << "host_path=" << utf8(executable.data())
                         << "\nhost_sha256=not_computed_at_launch\n";
            identity.close();
            if (!identity && log_) log_->write(L"[runtime] diagnostic host identity unavailable");
            const std::wstring context = joinPath(
                runEvidence_.directory, L"run_context.conf");
            _wputenv_s(L"KIKI_RUN_DIR", runEvidence_.directory.c_str());
            SetEnvironmentVariableW(L"KIKI_RUN_DIR",
                                    runEvidence_.directory.c_str());
            _wputenv_s(L"KIKI_RUN_CONTEXT", context.c_str());
            SetEnvironmentVariableW(L"KIKI_RUN_CONTEXT", context.c_str());
        }
    }


    profileId_ = canonicalProfileId;
    const auto bankAt = settings.debugLogs ? GetTickCount64() : 0;
    const auto bank = utf8(settings.nodeLcdBankPath);
    auto options = engine::record<kiki_host_options>();
    options.required_capabilities = KIKI_HOST_CAP_AUDIO_S16 | KIKI_HOST_CAP_CPU_FRAME |
                                    KIKI_HOST_CAP_REALTIME_SWITCH | KIKI_HOST_CAP_SIGNALS;
    options.system_id = machine.system_id;
    options.profile_id = profile.c_str();
    options.game_path = game.c_str();
    options.sysroot_path = sysroot.c_str();
    options.state_path = state.c_str();
    options.node_lcd_bank = bank.empty() ? nullptr : bank.c_str();
    options.run_dir = runDirectory.empty() ? nullptr : runDirectory.c_str();
    options.player_uuid = playerUuid.empty() ? nullptr : playerUuid.c_str();
    options.flags = settings.videoDecode ? KIKI_HOST_OPTION_VIDEO_DECODE : 0;
    if (rom_launch::runtimeOptionEnabled(runtimeOptions, rom_launch::RuntimeOption::InsiderConnected))
        options.flags |= KIKI_HOST_OPTION_ONLINE;
#ifdef KIKI_HOST_OPTION_IC_TESTING
    // Run ROM can report testing presence on paired cabinets even when the
    // local card reader is off. Leave older runtime option masks intact.
    if (!(options.flags & KIKI_HOST_OPTION_ONLINE)) {
        auto mode = engine::record<kiki_host_ic_pair_state>();
        if (!engine_->api().ic_pair(KIKI_IC_MODE,nullptr,&mode) && mode.seconds)
            options.flags |= KIKI_HOST_OPTION_IC_TESTING;
    }
#endif
    options.topper = rom_launch::runtimeOptionEnabled(runtimeOptions, rom_launch::RuntimeOption::Topper) ? 2 : 1;
    topperFitted_ = options.topper == 2;
    chestEnabled_ = DndTopperMotor::supported(profileId_, topperFitted_);
    chest_ = {};
    chest_.last = GetTickCount64();
    chestEndpoint_ = -1;
    chestApplied_ = -2;
    const auto loadAt = settings.debugLogs ? GetTickCount64() : 0;
    auto status = engine_->open(options);
    runtime_ = session_ = engine_->session();
    const auto startAt = settings.debugLogs ? GetTickCount64() : 0;
    if (!status) status = engine_->start();
    const PauseCall pause = machine.capabilities & KIKI_HOST_CAP_PAUSE ? engine_->api().set_paused : nullptr;
    if (status != KIKI_STATUS_OK) {
        const std::wstring detail = runtimeError(status);
        if (log_) log_->write(L"[runtime] start failed: " + detail);
        if (error) *error = detail;
        stop();
        return false;
    }
    /* The display name has no create-time field; hand it to runtimes that
     * accept live identity changes so the first login already shows it. */
    if (!playerName.empty() && api_.setPlayerIdentity)
        api_.setPlayerIdentity(runtime_, playerUuid.c_str(),
                               playerName.c_str());
    resetOutputSampling();
    {
        std::lock_guard outputGuard(outputChangeMutex_);
        switchHistory_ = {};
        outputChanges_.clear();
        latestOutputChangeSequence_ = 0;
    }
    {
        std::lock_guard displayTextGuard(displayTextMutex_);
        displayTextHistory_.clear();
        latestDisplayTextSequence_ = 0;
    }
    meter_ = {};
    std::wstring audioError;

    if (!audio_.start(*engine_, log_, &audioError) && log_) log_->write(L"[audio] unavailable: " + audioError);
    pauseCall_ = pause;
    sessionId_ = nextSessionId();
    if (!startOutputAcquisition(error)) {
        stop();
        return false;
    }
    startDisplayAcquisition();
    runEvidence_.startupCompleted = true;
    if (log_) {
        std::wstring message = L"[runtime] started";
        if (settings.debugLogs && preflight.requestedAt && preflight.queuedAt >= preflight.requestedAt &&
            hostAt >= preflight.queuedAt) {
            const auto now = GetTickCount64();
            message += L" preflight_ms=" + std::to_wstring(preflight.queuedAt - preflight.requestedAt) +
                L" resolve_ms=" + std::to_wstring(hostAt - preflight.queuedAt) +
                L" host_setup_ms=" + std::to_wstring(bankAt - hostAt) +
                L" lcd_ms=" + std::to_wstring(loadAt - bankAt) +
                L" load_ms=" + std::to_wstring(startAt - loadAt) +
                L" start_ms=" + std::to_wstring(now - startAt) +
                L" request_to_host_ready_ms=" + std::to_wstring(now - preflight.requestedAt);
        }
        log_->write(message);
    }
    return true;
}

bool RuntimeHost::setPaused(bool paused) {
    if (!pauseCall_ || !runtime_ || !running()) return false;
    if (paused == paused_) return true;
    if (pauseCall_(session_, paused ? 1u : 0u)) return false;
    paused_ = paused;
    return true;
}

void RuntimeHost::stop() {
    pauseCall_ = nullptr;
    stopOutputAcquisition();
    paused_ = false;
    chestEnabled_ = topperFitted_ = false;
    chestEndpoint_ = -1;
    observedRunning_ = false;
    stopDisplayAcquisition();
    runRomRequestedAt_ = 0;
    if (startupTiming_) startupTiming_->finish();
    startupTiming_.reset();
    audio_.stop();
    if (system_) {
        if (log_) log_->write(L"[system] " + system_->stateText() + L" " + system_->diagnostics());
        // Shutting a machine down can take tens of seconds; it happens on its own thread.
        if (log_) log_->write(L"[system] stopping in the background");
        system_retirement::retire(std::move(system_));
    }
    const bool failed = runtime_ && api_.state &&
                        api_.state(runtime_) == KIKI_RUNTIME_FAILED;
    writeRunDiagnosticsSnapshot(failed ? "runtime_failed" : "shutdown");
    if (runtime_) {
        if (log_) log_->write(L"[runtime] stopping");
        for (const auto &[name, checkpoint] : checkpoints_) {
            (void)name;
            api_.checkpointDestroy(checkpoint);
        }
        checkpoints_.clear();

        const auto closed = engine_->close();
        if (closed != KIKI_HOST_OK) {
            // The host still owns the session. Retain the lease, DLL and
            // environment until a later UI tick can complete teardown.
            if (!stopPending_ && log_) log_->write(L"[runtime] waiting for session teardown");
            stopPending_ = true;
            if (closed != KIKI_HOST_BUSY && !stopFailed_) {
                stopFailed_ = true;
                (void)writeRuntimeRunSummary(runEvidence_, failed, true);
            }
            return;
        }
        stopPending_ = false;
        stopFailed_ = stopFailed_ || !engine_->shutdownError().empty();
        session_ = nullptr;
        runtime_ = nullptr;
        if (log_) log_->write(engine_->shutdownError().empty() ? std::wstring(L"[runtime] stopped")
            : L"[runtime] shutdown failed: " + std::filesystem::u8path(engine_->shutdownError()).wstring());
    }
    if (!runEvidence_.directory.empty() &&
        !writeRuntimeRunSummary(runEvidence_, failed, stopFailed_) &&
        log_)
        log_->write(L"[runtime] run summary unavailable");

    engine_.reset();
    rom_launch::restoreRuntimeOptionsEnvironment(&runtimeOptionsEnvironment_);
    api_ = {};
    runtimePath_.clear();
    profileId_.clear();
    runEvidence_ = {};
    diagnosticsWritten_ = false;
    resetOutputSampling();
    {
        std::lock_guard outputGuard(outputChangeMutex_);
        switchHistory_ = {};
        outputChanges_.clear();
        latestOutputChangeSequence_ = 0;
    }
    {
        std::lock_guard displayTextGuard(displayTextMutex_);
        displayTextHistory_.clear();
        latestDisplayTextSequence_ = 0;
    }
    releaseStateLease();
    if (ownsEnvironment_) {
        _wputenv_s(L"KIKI_RUN_EPOCH_MS", L"");
        SetEnvironmentVariableW(L"KIKI_RUN_EPOCH_MS", nullptr);
        _wputenv_s(L"KIKI_RUN_DIR", L"");
        SetEnvironmentVariableW(L"KIKI_RUN_DIR", nullptr);
        _wputenv_s(L"KIKI_RUN_CONTEXT", L"");
        SetEnvironmentVariableW(L"KIKI_RUN_CONTEXT", nullptr);
        configureRuntimeDebugEnvironment(false);
        ownsEnvironment_ = false;
    }
    std::lock_guard<std::mutex> guard(displayMutex_);
    display_ = {};
    rawDisplay_.clear();
    secondaryDisplay_.reset();
    rawSecondaryDisplay_.clear();
    meter_ = {};
    observedDisplaySequence_ = 0;
}

bool RuntimeHost::running() const {
    if (stopPending_) return false;
    if (system_) return system_->running();
    if (!session_) return false;
    kiki_host_status status{};
    status.size = sizeof(status); status.abi = KIKI_HOST_ABI;

    const auto result = engine_->api().get_status(session_, &status);
    if (result == KIKI_HOST_BUSY) return observedRunning_.load();
    return result == KIKI_HOST_OK && status.state == KIKI_HOST_RUNNING;
}

std::wstring RuntimeHost::stateText(bool *failed) const {
    if (system_) return system_->stateText(failed);
    const auto state = runtime_ && api_.state ? api_.state(runtime_) : KIKI_RUNTIME_STOPPED;
    if (failed) *failed = state == KIKI_RUNTIME_FAILED;
    switch (state) {
        case KIKI_RUNTIME_CREATED: return L"Created";
        case KIKI_RUNTIME_LOADED: return L"Loaded";
        case KIKI_RUNTIME_RUNNING: return profileId_.empty() ? L"Running (profile-free)" : L"Running";
        case KIKI_RUNTIME_STOPPED: return L"Stopped";
        case KIKI_RUNTIME_FAILED:
            return L"Failed: " + runtimeError(KIKI_STATUS_INTERNAL_ERROR);
        default: return L"Unknown";
    }
}


}  // namespace kiki::native
