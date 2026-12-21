#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeHostDetail.h"
#include "IcEventPage.h"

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

bool RuntimeHost::saveCheckpoint(const std::wstring &name,
                                 std::wstring *error) {
    if (!running() || !checkpointsAvailable()) {
        if (error) *error = L"The active session does not support checkpoints.";
        return false;
    }
    if (!checkpoint::isValidName(name)) {
        if (error) *error = checkpoint::nameRequirements();
        return false;
    }
    if (checkpoints_.count(name)) {
        if (error) *error = L"A checkpoint named '" + name + L"' already exists.";
        return false;
    }
    stopOutputAcquisition();
    stopDisplayAcquisition();
    audio_.stop();
    kiki_runtime_checkpoint_t *checkpoint = nullptr;
    const int32_t status = api_.checkpointCreate(runtime_, &checkpoint);
    std::wstring audioError;
    if (!audio_.start(
        *engine_,
        log_, &audioError) && log_)
        log_->write(L"[audio] unavailable after checkpoint save: " + audioError);
    startDisplayAcquisition();
    std::wstring outputError;
    const bool observing = startOutputAcquisition(&outputError);
    if (status != KIKI_STATUS_OK || !checkpoint || !observing) {
        if (checkpoint) api_.checkpointDestroy(checkpoint);
        if (error) *error = observing ? runtimeError(status) : outputError;
        return false;
    }
    kiki_checkpoint_info_t info{};
    info.struct_size = sizeof(info);
    if (api_.checkpointGetInfo(checkpoint, &info) != KIKI_STATUS_OK) {
        api_.checkpointDestroy(checkpoint);
        if (error) *error = L"The runtime returned invalid checkpoint metadata.";
        return false;
    }
    checkpoints_[name] = checkpoint;
    if (log_) log_->write(L"[checkpoint] saved " + name);
    if (error) error->clear();
    return true;
}

bool RuntimeHost::restoreCheckpoint(const std::wstring &name,
                                    std::wstring *error) {
    const auto found = checkpoints_.find(name);
    if (!running() || found == checkpoints_.end()) {
        if (error) *error = L"That checkpoint is not available in this runtime session.";
        return false;
    }
    stopOutputAcquisition();
    stopDisplayAcquisition();
    audio_.stop();
    const int32_t status = api_.checkpointRestore(runtime_, found->second);
    std::wstring audioError;
    if (!audio_.start(
        *engine_,
        log_, &audioError) && log_)
        log_->write(L"[audio] unavailable after checkpoint restore: " + audioError);
    if (status != KIKI_STATUS_OK) {
        startDisplayAcquisition();
        std::wstring outputError;
        const bool observing = startOutputAcquisition(&outputError);
        if (error) *error = runtimeError(status) +
            (observing ? L"" : L"; " + outputError);
        return false;
    }
    resetOutputSampling();
    rawDisplay_.clear();
    rawSecondaryDisplay_.clear();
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
    {
        std::lock_guard<std::mutex> guard(displayMutex_);
        display_ = {};
        secondaryDisplay_.reset();
        meter_ = {};
        observedDisplaySequence_ = 0;
    }
    startDisplayAcquisition();
    std::wstring outputError;
    ++sessionId_;
    if (!sessionId_) ++sessionId_;
    const bool observing = startOutputAcquisition(&outputError);
    if (!observing) {
        if (error) *error = L"Checkpoint restored, but " + outputError;
        return false;
    }
    if (log_) log_->write(L"[checkpoint] restored " + name);
    if (error) error->clear();
    return true;
}

bool RuntimeHost::dropCheckpoint(const std::wstring &name,
                                 std::wstring *error) {
    const auto found = checkpoints_.find(name);
    if (found == checkpoints_.end()) {
        if (error) *error = L"That checkpoint is not available in this runtime session.";
        return false;
    }
    api_.checkpointDestroy(found->second);
    checkpoints_.erase(found);
    if (log_) log_->write(L"[checkpoint] dropped " + name);
    if (error) error->clear();
    return true;
}

std::vector<std::wstring> RuntimeHost::checkpointNames() const {
    std::vector<std::wstring> names;
    names.reserve(checkpoints_.size());
    for (const auto &[name, checkpoint] : checkpoints_) {
        (void)checkpoint;
        names.push_back(name);
    }
    return names;
}

bool RuntimeHost::insiderConnectedEvents(
    std::uint64_t afterSequence, std::vector<RuntimeIcEvent> *events,
    std::uint64_t *latestSequence, std::uint64_t *droppedBeforeSequence,
    std::wstring *error) const {
    if (!events || !latestSequence || !droppedBeforeSequence) {
        if (error) *error = L"The Insider Connected event destination is incomplete.";
        return false;
    }
    events->clear();
    if (!running() || !api_.readIcEvents) {
        if (error)
            *error = running()
                ? L"This runtime predates the Insider Connected event stream."
                : L"Start a local ROM session to observe Insider Connected traffic.";
        return false;
    }
    std::array<kiki_ic_event_t, 32> observed{};
    std::size_t count = 0;
    std::uint64_t head = 0, dropped = 0;
    const int32_t status = api_.readIcEvents(
        runtime_, afterSequence, observed.data(), observed.size(), &count,
        &head, &dropped);
    const bool partial = status == KIKI_STATUS_BUFFER_TOO_SMALL;
    if (status != KIKI_STATUS_OK && !partial) {
        if (error) *error = runtimeError(status);
        return false;
    }
    // Consume at most one page per existing UI tick. A compatible runtime
    // with a larger ring may fill the buffer and leave more for the next tick.
    const auto cursor = ic_events::pageCursor(afterSequence, head, observed, count, partial);
    if (!cursor) {
        if (error) *error = L"The runtime returned an invalid Insider Connected event page.";
        return false;
    }
    *latestSequence = *cursor;
    *droppedBeforeSequence = dropped;
    events->reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const auto &source = observed[index];
        RuntimeIcEvent event;
        event.sequence = source.sequence;
        event.uptimeMicroseconds = source.uptime_us;
        event.outgoing = source.direction == KIKI_IC_EVENT_REQUEST;
        event.truncated = (source.flags & KIKI_IC_EVENT_BODY_TRUNCATED) != 0;
        event.httpStatus = source.http_status;
        event.bodyBytes = source.body_bytes;
        event.method = fixedWide(source.method);
        event.url = fixedWide(source.url);
        event.contentType = fixedWide(source.content_type);
        event.body = fixedWide(source.body);
        events->push_back(std::move(event));
    }
    if (error) error->clear();
    return true;
}


}  // namespace kiki::native
