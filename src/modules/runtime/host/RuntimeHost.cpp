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

RuntimeHost::RuntimeHost() = default;
bool RuntimeHost::observedRunning() const { return system_ ? system_->running() : observedRunning_.load(); }

uint64_t RuntimeHost::nextSessionId() {
    static std::atomic<uint64_t> next{0};
    return ++next;
}

RuntimeHost::~RuntimeHost() {
    stop();
}

bool RuntimeHost::loadLibrary(const PortablePaths &paths,
                              const std::wstring &requestedPath,
                              const RuntimeProbe &probe,
                              std::wstring *error) {
    runtimePath_ = findRuntime(paths, requestedPath, {});
    if (runtimePath_.empty()) {
        if (error)
            *error = requestedPath.empty()
                         ? L"Runtime DLL was not found beside Kiki or one directory above it."
                         : L"Configured runtime DLL does not exist.";
        return false;
    }
    const auto installation = runtime_installation::inspect(runtimePath_);
    if (!installation.ready()) {
        if (error)
            *error = L"The selected runtime installation is incomplete. "
                     L"Missing beside the runtime DLL: " +
                     runtime_installation::missingFilesMessage(installation);
        return false;
    }
    if (!probe.validatedFor(runtimePath_)) {
        const auto graphics =
            runtime_installation::probeRequiredGraphicsLibraries(installation);
        if (!graphics.ready()) {
            if (error)
                *error =
                    L"The selected runtime's EGL/GLES files exist, but Windows cannot load them. " +
                    runtime_installation::loadFailuresMessage(graphics);
            return false;
        }
    }

    engine_ = std::make_unique<engine::Engine>();
    std::string reason;
    if (!engine_->load(runtimePath_, reason)) {
        if (error) *error = wide(reason);
        return false;
    }
    if (engine_->api().spike_tools(&api_, sizeof(api_)) || api_.revision != 1 || api_.size != sizeof(api_)) {
        if (error) *error = L"Incompatible machine tools";
        return false;
    }
    return true;
}

std::wstring RuntimeHost::runtimeError(int32_t status) const {
    std::wstring message = wide(api_.statusString ? api_.statusString(status) : "runtime error");
    if (runtime_ && api_.lastError) {
        const char *detail = api_.lastError(runtime_);
        if (detail && *detail) message += L": " + wide(detail);
    }
    return message;
}


}  // namespace kiki::native
