#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeHostDetail.h"
#include "RuntimeOutputPump.h"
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

// Only the local ROM owns these contacts. VPX has its own table mechanism.
// The acquisition lock serializes this with synchronous diagnostic drains.
void RuntimeHost::serviceChest() {
    const auto now = GetTickCount64();
    if (now - chest_.last < 10) return;
    kiki_host_signal signals[128]{};
    uint32_t count = 0;
    for (int batch = 0; batch < 16; ++batch) {
        const auto rc = engine_->api().read_signals(session_, signals, 128, sizeof(signals[0]), &count);
        // A quiet queue is not a stop command. The last signed drive stays
        // in force until the board publishes a change, just as in VPX.
        if (rc == KIKI_HOST_END || rc == KIKI_HOST_BUSY) break;
        if (rc != KIKI_HOST_OK || count > 128) { chest_.demand = 0; break; }
        for (uint32_t i = 0; i < count; ++i)
            if (signals[i].kind == KIKI_OUTPUT_MOTOR && signals[i].number == 403)
                chest_.demand = static_cast<int32_t>(signals[i].value);
        if (count < 128) break;
    }
    if (chestApplied_ == -2) chest_.last = now;
    chest_.advance(now, paused());
    const int endpoint = chest_.endpoint();
    if (endpoint == chestApplied_ || paused()) return;
    // Open the departing contact before closing the arriving contact.
    static constexpr const char *ids[] = {"T3", "T1", "T2"};
    for (int i = 0; i < 3; ++i)
        if (i != endpoint && (chestApplied_ == -2 || i == chestApplied_) &&
            engine_->api().set_switch_id(session_, ids[i], 0) != KIKI_HOST_OK) return;
    if (endpoint >= 0 && engine_->api().set_switch_id(session_, ids[endpoint], 1) != KIKI_HOST_OK) return;
    chestApplied_ = endpoint;
    if (endpoint >= 0) chestEndpoint_ = endpoint;
}

void RuntimeHost::acquireElectricalOutputs() {
    if (!running() || !api_.pollDevbus) return;
    if (chestEnabled_) serviceChest();
    drainRuntimeOutputs(api_, runtime_, [this](const kiki_coil_event_t &coil) {
        if (startupTiming_ && coil.value)
            startupTiming_->event(true, std::to_string(coil.manual_id), coil.value, coil.duration_ms);
    }, [this](const auto &events, size_t available) {
        std::lock_guard lock(outputChangeMutex_);
        for (size_t index = 0; index < available; ++index) {
            const kiki_devbus_event_t &event = events[index];
            if (event.kind == KIKI_DEVBUS_SWITCH) {
                switchHistory_.append({0, event.sequence, event.timestamp_ns,
                    fixedWide(event.manual_id), fixedWide(event.name),
                    event.logical != 0, true});
                continue;
            }
            // CoilConfig carries rule parameters, not electrical activity.
            if (event.kind == KIKI_DEVBUS_DRIVER &&
                fixedWide(event.operation) == L"config") continue;
            RuntimeOutputChange change;

            change.manualId = fixedWide(event.manual_id);
            change.name = fixedWide(event.name);
            if (event.kind == KIKI_DEVBUS_DRIVER) {
                change.kind = L"COIL";
                change.value = static_cast<std::int64_t>(event.level);
            } else if (event.kind == KIKI_DEVBUS_SERVO) {
                change.kind = L"COIL";
                change.value = static_cast<std::int32_t>(event.position);
            } else if (event.kind == KIKI_DEVBUS_LAMP && event.lamp_kind == 7) {
                change.kind = L"COIL";
                change.value = event.level;
            } else if (event.kind == KIKI_DEVBUS_LAMP) {
                // Devbus carries command targets; current lighting comes from
                // the separate level sampler below.
                const std::wstring kind = event.lamp_kind == KIKI_MACHINE_LAMP_GI
                    ? L"GI" : L"LAMP";
                outputNames_[{kind, change.manualId}] = change.name;
                continue;
            } else {
                continue;
            }
            const auto family = (event.kind == KIKI_DEVBUS_SERVO || event.kind == KIKI_DEVBUS_LAMP) ? L"servo:" : L"driver:";
            auto identity = change.manualId;
            if (identity.empty()) identity = fixedWide(event.address);
            if (identity.empty()) identity = fixedWide(event.wire_label);
            if (identity.empty()) identity = std::to_wstring(event.slot) + L":" + std::to_wstring(event.index);
            change.deviceKey = std::wstring(family) + identity;
            change.operation = fixedWide(event.operation);
            change.observedMs = GetTickCount64();
            change.durationMs = event.duration_ms;
            change.durationKnown = event.kind == KIKI_DEVBUS_DRIVER || event.kind == KIKI_DEVBUS_SERVO;
            change.active = event.state != 0;
            change.powerKnown = event.kind != KIKI_DEVBUS_SERVO;
            change.sequence = ++latestOutputChangeSequence_;
            outputChanges_.push_back(std::move(change));
            if (outputChanges_.size() > 4096u)
                outputChanges_.pop_front();
        }
    });
    serviceOutputLevels();
}

void RuntimeHost::serviceOutputChanges() {
    if (system_) return; // The module adapter owns its single-consumer queues.
    // The UI can synchronously drain a causal bookmark while the worker runs,
    // but the runtime's single-consumer queues must never overlap.
    {
        std::lock_guard acquisitionLock(outputAcquisitionMutex_);
        acquireElectricalOutputs();
    }
    acquireDisplayText();
}

void RuntimeHost::acquireDisplayText() {
    std::lock_guard acquisitionLock(displayTextAcquisitionMutex_);
    if (!running()) return;
    if (api_.readDisplayText) {
        kiki_display_text_frame_t frame{};
        frame.struct_size = sizeof(frame);
        const std::uint64_t after = displayTextCursor();
        if (api_.readDisplayText(runtime_, 0, after, &frame) ==
                KIKI_STATUS_OK && frame.sequence > after) {
            RuntimeDisplayTextSnapshot snapshot;
            snapshot.sequence = frame.sequence;
            snapshot.ordered = !(frame.flags & KIKI_DISPLAY_TEXT_FRAME_OVERFLOW) &&
                frame.item_count <= KIKI_DISPLAY_TEXT_ITEM_CAPACITY;
            std::vector<std::pair<std::uint32_t, std::wstring>> ordered;
            for (std::uint32_t index = 0;
                 index < frame.item_count &&
                 index < KIKI_DISPLAY_TEXT_ITEM_CAPACITY; ++index) {
                const std::wstring text = wide(frame.items[index].text_utf8);
                if (!text.empty()) ordered.emplace_back(frame.items[index].draw_order, text);
            }
            std::stable_sort(ordered.begin(), ordered.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
            for (std::size_t i = 0; i < ordered.size(); ++i) {
                if (i && ordered[i-1].first == ordered[i].first) snapshot.ordered = false;
                snapshot.items.push_back(std::move(ordered[i].second));
            }
            std::lock_guard displayGuard(displayTextMutex_);
            latestDisplayTextSequence_ = frame.sequence;
            displayTextHistory_.push_back(std::move(snapshot));
            if (displayTextHistory_.size() > 512u)
                displayTextHistory_.pop_front();
        }
    }
}

void RuntimeHost::resetOutputSampling() {
    std::lock_guard lock(outputChangeMutex_);
    lampValues_.fill(0);
    giValues_.fill(0);
    outputLevelsSequence_ = UINT64_MAX;
    outputActiveFades_ = 0;
    outputLevelsValid_ = false;
    outputNames_.clear();
    outputAcquisitionFailed_ = false;
}

void RuntimeHost::serviceOutputLevels() {
    if (!api_.readOutputLevels) return;
    LightingSample sample;
    auto &[lamps, gi, levels] = sample;
    // Retain compatibility with runtimes whose unchanged fast path predates
    // the terminal-fade publication fix.
    const auto after = outputActiveFades_ ? UINT64_MAX : outputLevelsSequence_;
    if (!sample.read(api_,runtime_,after)) {
        std::lock_guard lock(outputChangeMutex_);
        outputAcquisitionFailed_ = true;
        outputLevelsValid_ = false;
        outputLevelsSequence_ = UINT64_MAX;
        return;
    }
    std::lock_guard lock(outputChangeMutex_);
    outputLevelsSequence_ = levels.sequence;
    outputActiveFades_ = levels.active_fades;
    if (!levels.lamp_count && !levels.gi_count) return;
    if (!sample.complete()) {
        outputAcquisitionFailed_ = true;
        outputLevelsValid_ = false;
        outputLevelsSequence_ = UINT64_MAX;
        return;
    }
    if (!profileId_.empty() && !outputLevelsValid_ && api_.machineProfileGetLamp &&
        api_.machineProfileCount && api_.machineProfileGetInfo) {
        const auto profile = utf8(profileId_);
        for (size_t i = 0; i < api_.machineProfileCount(); ++i) {
            kiki_machine_profile_info_t info{};
            info.struct_size = sizeof(info);
            if (api_.machineProfileGetInfo(i, &info) != KIKI_STATUS_OK ||
                !info.profile_id_utf8 || profile != info.profile_id_utf8) continue;
            for (size_t lampIndex = 0; lampIndex < info.lamp_count; ++lampIndex) {
                kiki_machine_lamp_info_t lamp{};
                lamp.struct_size = sizeof(lamp);
                if (api_.machineProfileGetLamp(profile.c_str(), lampIndex, &lamp)
                    != KIKI_STATUS_OK) continue;
                const auto kind = lamp.kind == KIKI_MACHINE_LAMP_GI ? L"GI" : L"LAMP";
                outputNames_[{kind, wide(lamp.manual_id_utf8 ? lamp.manual_id_utf8 : "")}] =
                    wide(lamp.name_utf8 ? lamp.name_utf8 : "");
            }
        }
    }
    auto observe = [&](const auto &current, auto &previous,
                       const std::wstring &kind) {
        for (size_t id = 0; id < current.size(); ++id) {
            const auto before = outputLevelsValid_ ? previous[id] : 0;
            if (current[id] == before) continue;
            RuntimeOutputChange change;
            // Observation order is independent of native write sequences:
            // levels can change throughout a fade without a new command.
            change.sequence = ++latestOutputChangeSequence_;
            change.kind = kind;
            change.manualId = std::to_wstring(id);
            change.name = outputNames_[{kind, change.manualId}];
            change.value = current[id];
            outputChanges_.push_back(std::move(change));
            if (outputChanges_.size() > 4096u) outputChanges_.pop_front();
        }
        previous = current;
    };
    observe(lamps, lampValues_, L"LAMP");
    observe(gi, giValues_, L"GI");
    outputLevelsValid_ = true;
}

bool RuntimeHost::outputLevelsAvailable() const {
    if (system_) return system_->running();
    std::lock_guard lock(outputChangeMutex_);
    return outputLevelsValid_ && !outputAcquisitionFailed_;
}

bool RuntimeHost::readOutputChangesAfter(std::uint64_t sequence,
    std::vector<RuntimeOutputChange> *changes, std::wstring *error) const {
    if (system_) return system_->outputs(sequence, changes, error);
    if (!changes) return false;
    std::lock_guard lock(outputChangeMutex_);
    changes->clear();
    if (outputAcquisitionFailed_) {
        if (error) *error = L"Electrical observations failed; restart the local ROM before relying on lighting evidence.";
        return false;
    }
    if (sequence > latestOutputChangeSequence_ ||
        (!outputChanges_.empty() && sequence < outputChanges_.front().sequence - 1)) {
        if (error) *error = L"Output history was overwritten or rewound after the bookmark; the lighting evidence is incomplete.";
        return false;
    }
    for (const auto &change : outputChanges_)
        if (change.sequence > sequence) changes->push_back(change);
    if (error) error->clear();
    return true;
}

switch_history::Batch RuntimeHost::switchHistoryAfter(std::uint64_t after) const {
    if (system_) return system_->switchHistory(after);
    // Health metadata has its own demand-driven worker: never put a potentially
    // blocking inventory read on the electrical event acquisition thread.
    const auto observed = observedDeviceStates();
    std::lock_guard lock(outputChangeMutex_);
    auto result = switchHistory_.read(after);
    result.available = running();
    result.precise = !outputAcquisitionFailed_ && observed && observed->connected &&
        observed->sessionId == sessionId_ && GetTickCount64() - observed->sampledAt <= 1000;
    result.generation = sessionId_;
    result.profile = profileId_;
    if (observed) result.dropped = observed->devices.droppedEvents;
    return result;
}

std::uint64_t RuntimeHost::outputChangeCursor() const {
    if (system_) return system_->outputCursor();
    std::lock_guard lock(outputChangeMutex_);
    return latestOutputChangeSequence_;
}

std::vector<RuntimeOutputChange> RuntimeHost::outputChangesAfter(
    std::uint64_t sequence) const {
    std::lock_guard lock(outputChangeMutex_);
    std::vector<RuntimeOutputChange> result;
    if (system_) { system_->outputs(sequence, &result, nullptr); return result; }
    for (const RuntimeOutputChange &change : outputChanges_)
        if (change.sequence > sequence) result.push_back(change);
    return result;
}

std::uint64_t RuntimeHost::displayTextCursor() const {
    std::lock_guard lock(displayTextMutex_);
    return latestDisplayTextSequence_;
}

std::vector<RuntimeDisplayTextSnapshot> RuntimeHost::displayTextAfter(
    std::uint64_t sequence) const {
    std::lock_guard lock(displayTextMutex_);
    std::vector<RuntimeDisplayTextSnapshot> result;
    for (const RuntimeDisplayTextSnapshot &snapshot : displayTextHistory_)
        if (snapshot.sequence > sequence) result.push_back(snapshot);
    return result;
}


}  // namespace kiki::native
