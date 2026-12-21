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

bool RuntimeHost::guestSystemAvailable() const {
    return api_.getGuestMemoryRegions && api_.readGuestMemory &&
           api_.compareAndWriteGuestMemory;
}

bool RuntimeHost::guestThreads(std::vector<RuntimeGuestThread> *threads,
                               std::wstring *error) const {
    if (!threads) {
        if (error) *error = L"The thread destination is missing.";
        return false;
    }
    threads->clear();
    if (!running()) {
        if (error) *error = L"Start a local ROM session to inspect its guest process.";
        return false;
    }
    kiki_runtime_scheduler_diagnostics_t diagnostics{};
    diagnostics.struct_size = sizeof(diagnostics);
    const int32_t status = api_.getSchedulerDiagnostics(runtime_, &diagnostics);
    if (status != KIKI_STATUS_OK) {
        if (error) *error = runtimeError(status);
        return false;
    }
    const std::size_t count = std::min<std::size_t>(
        diagnostics.thread_count, KIKI_SCHEDULER_THREAD_CAPACITY);
    threads->reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const auto &source = diagnostics.threads[index];
        RuntimeGuestThread thread;
        thread.tid = source.tid;
        thread.name = fixedWide(source.name);
        thread.state = guestThreadState(source.state);
        thread.waitReason = guestThreadWaitReason(source.wait_reason);
        thread.programCounter = source.current_pc ? source.current_pc
                                                  : source.last_pc;
        thread.syscallCount = source.syscall_count;
        threads->push_back(std::move(thread));
    }
    if (error) error->clear();
    return true;
}

bool RuntimeHost::guestMemoryRegions(
    std::vector<RuntimeGuestMemoryRegion> *regions,
    std::uint64_t *topologyGeneration, std::wstring *error) const {
    if (!regions || !topologyGeneration) {
        if (error) *error = L"The memory-map destination is missing.";
        return false;
    }
    regions->clear();
    *topologyGeneration = 0;
    if (!running()) {
        if (error) *error = L"Start a local ROM session to inspect guest memory.";
        return false;
    }
    if (!guestSystemAvailable()) {
        if (error)
            *error = L"This runtime predates Guest System inspection. Install the latest runtime and restart Kiki.";
        return false;
    }
    std::size_t required = 0;
    int32_t status = api_.getGuestMemoryRegions(
        runtime_, nullptr, 0, &required, topologyGeneration);
    if (status != KIKI_STATUS_OK && status != KIKI_STATUS_BUFFER_TOO_SMALL) {
        if (error) *error = runtimeError(status);
        return false;
    }
    std::vector<kiki_runtime_guest_memory_region_t> observed(required);
    for (int attempt = 0; attempt < 3; ++attempt) {
        std::size_t count = observed.size();
        status = api_.getGuestMemoryRegions(
            runtime_, observed.empty() ? nullptr : observed.data(),
            observed.size(), &count, topologyGeneration);
        if (status == KIKI_STATUS_OK) {
            observed.resize(count);
            break;
        }
        if (status != KIKI_STATUS_BUFFER_TOO_SMALL || count <= observed.size()) {
            if (error) *error = runtimeError(status);
            return false;
        }
        observed.assign(count, {});
    }
    if (status != KIKI_STATUS_OK) {
        if (error) *error = L"The guest address map changed too quickly to inspect.";
        return false;
    }
    regions->reserve(observed.size());
    for (const auto &source : observed) {
        RuntimeGuestMemoryRegion region;
        region.base = source.base;
        region.size = source.size;
        region.presentBytes = source.present_bytes;
        region.backingOffset = source.backing_offset;
        region.protection = source.protection;
        region.kind = source.kind;
        region.flags = source.flags;
        region.name = fixedWide(source.name);
        regions->push_back(std::move(region));
    }
    if (error) error->clear();
    return true;
}

bool RuntimeHost::readGuestMemory(std::uint64_t address, std::size_t length,
                                  std::vector<std::uint8_t> *bytes,
                                  std::wstring *error) const {
    if (!bytes || !length || length > KIKI_GUEST_MEMORY_READ_MAX) {
        if (error) *error = L"Choose between 1 byte and 64 KiB to read.";
        return false;
    }
    if (!running() || !guestSystemAvailable()) {
        if (error)
            *error = running()
                ? L"Install the latest runtime to read guest memory."
                : L"Start a local ROM session to read guest memory.";
        return false;
    }
    bytes->assign(length, 0);
    const int32_t status =
        api_.readGuestMemory(runtime_, address, bytes->data(), bytes->size());
    if (status != KIKI_STATUS_OK) {
        bytes->clear();
        if (error) *error = runtimeError(status);
        return false;
    }
    if (error) error->clear();
    return true;
}

bool RuntimeHost::compareAndWriteGuestMemory(
    std::uint64_t address, const std::vector<std::uint8_t> &expected,
    const std::vector<std::uint8_t> &replacement,
    std::uint64_t expectedTopologyGeneration, bool allowProtectionOverride,
    std::uint64_t *observedTopologyGeneration, std::wstring *error) {
    if (expected.empty() || expected.size() != replacement.size() ||
        expected.size() > KIKI_GUEST_MEMORY_WRITE_MAX ||
        !expectedTopologyGeneration || !observedTopologyGeneration) {
        if (error) *error = L"The guarded memory edit is incomplete.";
        return false;
    }
    if (!running() || !guestSystemAvailable()) {
        if (error)
            *error = running()
                ? L"Install the latest runtime to edit guest memory."
                : L"Start a local ROM session to edit guest memory.";
        return false;
    }
    const std::uint32_t flags = allowProtectionOverride
        ? KIKI_GUEST_MEMORY_WRITE_ALLOW_PROTECTION_OVERRIDE : 0u;
    const int32_t status = api_.compareAndWriteGuestMemory(
        runtime_, address, expected.data(), replacement.data(), expected.size(),
        expectedTopologyGeneration, flags, observedTopologyGeneration);
    if (status != KIKI_STATUS_OK) {
        if (error)
            *error = status == KIKI_STATUS_INVALID_STATE
                ? L"Guest memory changed after it was read. Read it again before applying or undoing the edit."
                : status == KIKI_STATUS_INVALID_ARGUMENT
                ? L"That memory range is not writable. Enable the protected/code patch option only when you intentionally need it."
                : runtimeError(status);
        return false;
    }
    if (error) error->clear();
    return true;
}


}  // namespace kiki::native
