#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeHostDetail.h"
#include "StartupTiming.h"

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

bool RuntimeHost::motionFeedback(uint32_t axis, double position, bool sensor, std::wstring *error) {
    if (system_) return system_->motionFeedback(axis, position, sensor, error);
    if (error) *error = L"This provider does not expose native mechanism feedback.";
    return false;
}

bool RuntimeHost::setSwitch(const std::wstring &manualId, bool closed,
                            std::wstring *error) {
    if (system_) return system_->setSwitch(manualId, closed, error);
    if (!running()) {
        if (error) *error = L"The runtime is not running.";
        return false;
    }
    const std::string id = utf8(manualId);

    const int32_t status = engine_->api().set_switch_id(session_, id.c_str(), closed ? 1 : 0);
    if (startupTiming_) startupTiming_->event(false, id, closed, status);
    if (status == KIKI_STATUS_OK) return true;
    if (error) *error = runtimeError(status);
    return false;
}

bool RuntimeHost::queueQrScan(const std::string &payload,
                              std::wstring *error) {
    if (!runtime_ || !api_.queueQrScan) {
        if (error) *error = L"Start a ROM before scanning a QR code.";
        return false;
    }
    const int32_t status = api_.queueQrScan(runtime_, payload.c_str());
    if (status != KIKI_STATUS_OK) {
        if (error) *error = runtimeError(status);
        return false;
    }
    if (error) error->clear();
    return true;
}

bool RuntimeHost::playerIdentityUpdateAvailable() const {
    return runtime_ && api_.setPlayerIdentity;
}

bool RuntimeHost::setPlayerIdentity(const std::string &playerUuid,
                                    const std::string &playerName,
                                    std::wstring *error,
                                    const std::string &playerAvatar,
                                    const std::string &playerColor) {
    if (!runtime_) {
        if (error) *error = L"Start a ROM before switching its player.";
        return false;
    }
#ifdef KIKI_LOCAL_ROM_ONLY
    (void)playerAvatar;
    (void)playerColor;
#else
    /* Avatar and color travel by file, not by ABI: the runtime's offline
     * Insider Connected server reads them at the next login. */
    if (!statePath_.empty()) {
        std::wstring profileFailure;
        if (!writeInsiderPlayerProfile(
                statePath_, playerUuid, playerName, playerAvatar, playerColor,
                &profileFailure) && log_)
            log_->write(L"[runtime] Insider player profile not written: " +
                        profileFailure);
    }
#endif
    if (!api_.setPlayerIdentity) {
        if (error)
            *error = L"This runtime predates live player changes; restart the ROM to apply the player.";
        return false;
    }
    const int32_t status = api_.setPlayerIdentity(
        runtime_, playerUuid.c_str(), playerName.c_str());
    if (status != KIKI_STATUS_OK) {
        if (error) *error = runtimeError(status);
        return false;
    }
    if (error) error->clear();
    return true;
}

bool RuntimeHost::switchStates(std::vector<RuntimeSwitchState> *states,
                               std::wstring *error) const {
    if (!states) {
        if (error) *error = L"The switch-state destination is missing.";
        return false;
    }
    states->clear();
    if (system_) {
        const auto sample = system_->observation();
        if (sample) *states = sample->switches;
        if (!sample && error) *error = L"System inventory is not available yet.";
        return sample && sample->switchesAvailable;
    }
    if (running() && profileId_.empty()) {
        if (error) *error = L"Profile-free discovery is running. Its switch inventory is not yet exposed to the Switch Matrix; no registered profile is substituted.";
        return false;
    }
    if (!running() || profileId_.empty() || !api_.machineProfileGetSwitch ||
        !api_.getSwitchDiagnosticsId) {
        if (error) *error = L"The running profile's switch inventory is unavailable.";
        return false;
    }

    const std::string profile = utf8(profileId_);
    size_t switchCount = 0;
    const size_t profileCount = api_.machineProfileCount();
    for (size_t profileIndex = 0; profileIndex < profileCount; ++profileIndex) {
        kiki_machine_profile_info_t profileInfo{};
        profileInfo.struct_size = sizeof(profileInfo);
        if (api_.machineProfileGetInfo(profileIndex, &profileInfo) ==
                KIKI_STATUS_OK && profileInfo.profile_id_utf8 &&
            _stricmp(profileInfo.profile_id_utf8, profile.c_str()) == 0) {
            switchCount = profileInfo.switch_count;
            break;
        }
    }
    if (!switchCount) {
        if (error) *error = L"The active profile is absent from the runtime catalog.";
        return false;
    }
    std::set<std::wstring> seen;
    for (size_t index = 0; index < switchCount; ++index) {
        kiki_machine_switch_info_t info{};
        info.struct_size = sizeof(info);
        const int32_t status =
            api_.machineProfileGetSwitch(profile.c_str(), index, &info);
        if (status != KIKI_STATUS_OK) {
            if (error) *error = runtimeError(status);
            states->clear();
            return false;
        }
        RuntimeSwitchState state;
        state.manualId = wide(info.manual_id_utf8 ? info.manual_id_utf8 : "");
        if (state.manualId.empty() || _wcsicmp(state.manualId.c_str(), L"C21") == 0 ||
            _wcsicmp(state.manualId.c_str(), L"C22") == 0 ||
            _wcsicmp(state.manualId.c_str(), L"C23") == 0 ||
            !seen.insert(state.manualId).second)
            continue;
        state.address = wide(info.address_utf8 ? info.address_utf8 : "");
        state.name = wide(info.name_utf8 ? info.name_utf8 : "");
        kiki_switch_diagnostics_t diagnostics{};
        diagnostics.struct_size = sizeof(diagnostics);
        if (api_.getSwitchDiagnosticsId(runtime_, info.manual_id_utf8,
                                        &diagnostics) == KIKI_STATUS_OK) {
            state.desiredClosed = diagnostics.desired_closed != 0;
            state.visibleClosed = diagnostics.visible_closed != 0;
            state.stateKnown = true;
        }
        states->push_back(std::move(state));
    }
    if (states->empty()) {
        if (error) *error = L"The active profile did not expose any actuatable switches.";
        return false;
    }
    if (error) error->clear();
    return true;
}

bool RuntimeHost::lampStates(std::vector<RuntimeLampState> *states,
                             std::wstring *error) {
    if (!states) {
        if (error) *error = L"The lamp-state destination is missing.";
        return false;
    }
    states->clear();
    if (system_) {
        const auto sample = system_->observation();
        if (sample) for (const auto &lamp : sample->devices.lamps)
            states->push_back({lamp.manualId, lamp.name, lamp.kind, static_cast<uint32_t>(lamp.value), lamp.active});
        return sample && sample->connected;
    }
    decltype(lampValues_) lamps;
    decltype(giValues_) gi;
    bool levelsValid = false;
    {
        std::lock_guard outputLock(outputChangeMutex_);
        lamps = lampValues_;
        gi = giValues_;
        levelsValid = outputLevelsValid_ && !outputAcquisitionFailed_;
    }
    if (!running() || profileId_.empty() || !api_.machineProfileGetLamp ||
        !api_.readOutputLevels || !levelsValid) {
        if (error) *error = L"Current lamp levels are unavailable; wait for a running ROM to publish them.";
        return false;
    }
    const std::string profile = utf8(profileId_);
    size_t lampCount = 0;
    for (size_t profileIndex = 0;
         profileIndex < api_.machineProfileCount(); ++profileIndex) {
        kiki_machine_profile_info_t info{};
        info.struct_size = sizeof(info);
        if (api_.machineProfileGetInfo(profileIndex, &info) == KIKI_STATUS_OK &&
            info.profile_id_utf8 &&
            _stricmp(info.profile_id_utf8, profile.c_str()) == 0) {
            lampCount = info.lamp_count;
            break;
        }
    }
    for (size_t index = 0; index < lampCount; ++index) {
        kiki_machine_lamp_info_t info{};
        info.struct_size = sizeof(info);
        if (api_.machineProfileGetLamp(profile.c_str(), index, &info) !=
            KIKI_STATUS_OK)
            continue;
        RuntimeLampState state;
        state.manualId = wide(info.manual_id_utf8 ? info.manual_id_utf8 : "");
        state.name = wide(info.name_utf8 ? info.name_utf8 : "");
        switch (info.kind) {
            case KIKI_MACHINE_LAMP_GI: state.kind = L"GI"; break;
            case KIKI_MACHINE_LAMP_FEATURE: state.kind = L"FEATURE"; break;
            case KIKI_MACHINE_LAMP_RGB_R: state.kind = L"RGB_R"; break;
            case KIKI_MACHINE_LAMP_RGB_G: state.kind = L"RGB_G"; break;
            case KIKI_MACHINE_LAMP_RGB_B: state.kind = L"RGB_B"; break;
            case KIKI_MACHINE_LAMP_FLASHER: state.kind = L"FLASHER"; break;
            case KIKI_MACHINE_LAMP_DIGITAL: state.kind = L"DIGITAL"; break;
            default: state.kind = L"LAMP"; break;
        }
        wchar_t *end = nullptr;
        const unsigned long manual = std::wcstoul(state.manualId.c_str(),
                                                   &end, 10);
        if (end && *end == L'\0' && manual <= UINT32_MAX) {
            if (info.kind == KIKI_MACHINE_LAMP_GI) {
                if (manual < gi.size()) state.value = gi[manual];
            } else if (manual < lamps.size()) {
                state.value = lamps[manual];
            }
        }
        state.active = state.value != 0;
        states->push_back(std::move(state));
    }
    if (states->empty()) {
        if (error) *error = L"The active profile did not expose any lamps.";
        return false;
    }
    if (error) error->clear();
    return true;
}


}  // namespace kiki::native
