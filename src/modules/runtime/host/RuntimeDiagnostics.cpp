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

bool RuntimeHost::startDiagnostics(RuntimeStartDiagnostics *diagnostics,
                                   std::wstring *error) const {
    if (!diagnostics) return false;
    *diagnostics = {};
    if (!running() || !api_.getStartDiagnostics) {
        if (error) *error = L"Start diagnostics are unavailable.";
        return false;
    }
    kiki_runtime_start_diagnostics_t source{};
    source.struct_size = sizeof(source);
    const int32_t status = api_.getStartDiagnostics(runtime_, &source);
    if (status != KIKI_STATUS_OK ||
        source.status != KIKI_START_DIAGNOSTICS_VALID) {
        if (error) *error = L"Start diagnostics are not conclusive yet.";
        return false;
    }
    diagnostics->valid = true;
    diagnostics->validFields = source.valid_fields;
    diagnostics->phaseMask = source.phase_mask;
    for (std::uint32_t index = 0;
         index < source.device_count &&
         index < KIKI_START_DIAGNOSTIC_DEVICE_CAPACITY; ++index) {
        const auto &device = source.devices[index];
        diagnostics->devices.push_back(
            {device.device_index, device.ball_count, wide(device.name)});
    }
    if (error) error->clear();
    return true;
}

bool RuntimeHost::scenarioHealth(RuntimeScenarioHealth *health,
                                 std::wstring *error) const {
    if (!health) return false;
    *health = {};
    {
        std::lock_guard lock(outputChangeMutex_);
        if (outputAcquisitionFailed_) {
            if (error) *error = L"Electrical observations failed during this session.";
            return false;
        }
    }
    if (!running() || !api_.getIoStats || !api_.getAudioStats ||
        !api_.getDisplayStats || !api_.getVideoStats ||
        !api_.getNodeIoStats) {
        if (error) *error = L"Runtime loss statistics are unavailable.";
        return false;
    }
    kiki_io_stats_t io{};
    kiki_audio_stats_t audio{};
    kiki_display_stats_t display{};
    kiki_video_stats_t video{};
    kiki_node_io_stats_t node{};
    io.struct_size = sizeof(io);
    audio.struct_size = sizeof(audio);
    display.struct_size = sizeof(display);
    video.struct_size = sizeof(video);
    node.struct_size = sizeof(node);
    if (api_.getIoStats(runtime_, &io) != KIKI_STATUS_OK ||
        api_.getAudioStats(runtime_, &audio) != KIKI_STATUS_OK ||
        api_.getDisplayStats(runtime_, 0, &display) != KIKI_STATUS_OK ||
        api_.getVideoStats(runtime_, &video) != KIKI_STATUS_OK ||
        api_.getNodeIoStats(runtime_, &node) != KIKI_STATUS_OK) {
        if (error) *error = L"Runtime loss statistics are not conclusive yet.";
        return false;
    }
    auto loss = [&](std::uint64_t value, const wchar_t *name) {
        if (value) health->losses.push_back(
            std::wstring(name) + L"=" + std::to_wstring(value));
    };
    loss(io.dropped_input_transitions, L"dropped input transitions");
    loss(io.dropped_output_events, L"dropped output events");
    loss(io.dropped_coil_events, L"dropped coil events");
    loss(audio.overrun_frames, L"audio overrun frames");
    loss(display.dropped_frames, L"display dropped frames");
    loss(display.renderer_errors, L"display renderer errors");
    loss(video.dropped_queue, L"video queue drops");
    loss(video.dropped_backend, L"video backend drops");
    loss(video.dropped_tokens, L"video token drops");
    loss(video.decode_errors, L"video decode errors");
    loss(node.observation_drops, L"node observation drops");
    loss(node.observation_resynchronization_required,
         L"node observation resynchronization required");
    health->conclusive = true;
    if (error) error->clear();
    return true;
}

bool RuntimeHost::profileProbe(const std::wstring &tag,
                               RuntimeProfileProbe *probe,
                               std::wstring *error) const {
    if (!probe) return false;
    *probe = {};
    if (!running() || !api_.getProfileProbes) {
        if (error) *error = L"Profile probes are unavailable.";
        return false;
    }
    kiki_runtime_profile_probe_diagnostics_t diagnostics{};
    diagnostics.struct_size = sizeof(diagnostics);
    if (api_.getProfileProbes(runtime_, &diagnostics) != KIKI_STATUS_OK ||
        !diagnostics.profile_verified ||
        (diagnostics.status != KIKI_PROFILE_PROBES_VALID &&
         diagnostics.status != KIKI_PROFILE_PROBES_PARTIAL)) {
        if (error) *error = L"Profile probes are not conclusive yet.";
        return false;
    }
    probe->conclusive = true;
    for (std::uint32_t index = 0;
         index < diagnostics.probe_count &&
         index < KIKI_PROFILE_PROBE_CAPACITY; ++index) {
        const auto &candidate = diagnostics.probes[index];
        if (_wcsicmp(wide(candidate.tag_utf8).c_str(), tag.c_str()) != 0)
            continue;
        probe->found = true;
        probe->valid = candidate.status == KIKI_PROFILE_PROBE_VALID;
        probe->value = candidate.value;
        probe->label = wide(candidate.label_utf8);
        if (error) error->clear();
        return true;
    }
    if (error) *error = L"The active profile has no probe named " + tag + L".";
    return true;
}

bool RuntimeHost::switchDiagnosticsAvailable(
    const std::wstring &manualId, std::wstring *error) const {
    if (!running() || !api_.getSwitchDiagnosticsId) {
        if (error) *error = L"Switch diagnostics are unavailable.";
        return false;
    }
    kiki_switch_diagnostics_t diagnostics{};
    diagnostics.struct_size = sizeof(diagnostics);
    const std::string encoded = utf8(manualId);
    if (api_.getSwitchDiagnosticsId(
            runtime_, encoded.c_str(), &diagnostics) != KIKI_STATUS_OK) {
        if (error) *error = L"Switch diagnostics are unavailable for " +
                            manualId + L".";
        return false;
    }
    if (error) error->clear();
    return true;
}

bool RuntimeHost::deviceStates(RuntimeDeviceSnapshot *snapshot,
                               std::wstring *error) const {
    if (!snapshot) {
        if (error) *error = L"The device-state destination is missing.";
        return false;
    }
    *snapshot = {};
    if (system_) {
        const auto sample = system_->observation();
        if (sample) *snapshot = sample->devices;
        if (!sample && error) *error = L"System observations are not available yet.";
        return sample && sample->connected;
    }
    if (!running() || !api_.getDevbusSnapshot) {
        if (error) *error = L"The running profile's device inventory is unavailable.";
        return false;
    }
    kiki_devbus_snapshot_t header{};
    header.struct_size = sizeof(header);
    int32_t status = api_.getDevbusSnapshot(runtime_, &header, nullptr);
    if ((status != KIKI_STATUS_OK &&
         status != KIKI_STATUS_BUFFER_TOO_SMALL) ||
        header.snapshot_version != KIKI_DEVBUS_VERSION) {
        if (error) *error = runtimeError(status);
        return false;
    }
    std::vector<kiki_devbus_event_t> entries;
    uint32_t required = header.total_entries;
    for (int attempt = 0; required && attempt < 3; ++attempt) {
        entries.assign(required, {});
        for (auto &entry : entries) entry.struct_size = sizeof(entry);
        header = {};
        header.struct_size = sizeof(header);
        header.entry_capacity = required;
        status = api_.getDevbusSnapshot(runtime_, &header, entries.data());
        if (status == KIKI_STATUS_OK &&
            header.snapshot_version == KIKI_DEVBUS_VERSION) {
            entries.resize(header.entry_count);
            break;
        }
        if (status != KIKI_STATUS_BUFFER_TOO_SMALL ||
            header.total_entries <= required) {
            if (error) *error = runtimeError(status);
            return false;
        }
        required = header.total_entries;
    }
    if (required && status != KIKI_STATUS_OK) {
        if (error) *error = L"The device inventory changed too quickly to snapshot.";
        return false;
    }
    snapshot->droppedEvents = header.dropped_events;
    for (const auto &entry : entries) {
        RuntimeDeviceState state;
        state.manualId = fixedWide(entry.manual_id);
        state.address = fixedWide(entry.address);
        if (state.address.empty()) state.address = fixedWide(entry.wire_label);
        state.name = fixedWide(entry.name);
        state.slot = static_cast<int>(entry.slot);
        state.index = static_cast<int>(entry.index);
        state.active = entry.state != 0;
        std::vector<RuntimeDeviceState> *family = nullptr;
        if (entry.kind == KIKI_DEVBUS_SWITCH) {
            state.kind = L"SWITCH";
            state.active = entry.logical != 0;
            state.value = state.active ? 1.0 : 0.0;
            family = &snapshot->switches;
        } else if (entry.kind == KIKI_DEVBUS_DRIVER) {
            state.kind = driverKind(entry.driver_kind);
            state.value = static_cast<double>(entry.level);
            family = &snapshot->drivers;
        } else if (entry.kind == KIKI_DEVBUS_SERVO) {
            state.kind = L"SERVO";
            state.value = static_cast<double>(
                static_cast<std::int32_t>(entry.position));
            family = &snapshot->servos;
        } else if (entry.kind == KIKI_DEVBUS_LAMP) {
            state.kind = lampKind(entry.lamp_kind);
            state.value = static_cast<double>(entry.level);
            family = entry.lamp_kind == 7 ? &snapshot->servos : &snapshot->lamps;
        }
        if (family) family->push_back(std::move(state));
    }
    if (error) error->clear();
    return true;
}


}  // namespace kiki::native
