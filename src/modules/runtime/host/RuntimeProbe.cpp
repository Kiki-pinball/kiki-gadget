#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RuntimeHostDetail.h"
#include "LinkedPlatforms.h"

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
#include <mutex>

namespace kiki::native {

using namespace detail;

RuntimeProbe probeRuntime(const PortablePaths &paths,
                          const std::wstring &requestedPath,
                          const std::wstring &vpxExecutable,
                          bool deepValidate) {
    RuntimeProbe result;
    result.path = findRuntime(paths, requestedPath, vpxExecutable);
    if (result.path.empty()) {
        result.detail = requestedPath.empty()
                            ? L"The matching Kiki runtime was not found beside Kiki, one directory above it, or in the selected VPX plugins\\kiki folder"
                            : L"The configured runtime DLL does not exist";
        return result;
    }
    const auto installation = runtime_installation::inspect(result.path);
    if (!installation.ready()) {
        result.detail =
            L"The selected runtime installation is incomplete. Keep "
            L"the runtime and graphics files together. Missing: " +
            runtime_installation::missingFilesMessage(installation);
        return result;
    }
    if (!deepValidate) {
        // Startup path: the files are present. Loading the ANGLE graphics
        // libraries and the 10 MB runtime to verify them takes seconds, so
        // that is deferred to the ROM launch, which loads them for real.
        result.ready = true;
        result.detail = L"Runtime files are present; validated at ROM launch";
        return result;
    }
    const auto graphics =
        runtime_installation::probeRequiredGraphicsLibraries(installation);
    if (!graphics.ready()) {
        result.detail =
            L"The selected runtime's EGL/GLES files exist, but Windows cannot load them. " +
            runtime_installation::loadFailuresMessage(graphics);
        return result;
    }

    engine::Engine host;
    std::string reason;
    if (!host.load(result.path, reason)) {
        result.detail = wide(reason);
        return result;
    }
    for (const auto& machine : host.catalog()) {
        if (!(machine.formats & KIKI_HOST_ROM_SET)) continue;
        if (machine.system == "spike2") result.spike2RomSets = true;
        else result.extendedRomSets = true;
    }
    result.ready = result.deepValidated = true;
    result.detail = L"Verified engine and catalog";
    return result;
}

bool probeRuntimeProfiles(const std::wstring &runtimePath, MachineProfiles *profiles,
                          std::wstring *error) {
    profiles->clear();
    engine::Engine host;
    std::string reason;
    RuntimeApi api{};
    if (runtimePath.empty() || !host.load(runtimePath, reason) ||
        host.api().spike_tools(&api, sizeof(api)) || api.revision != 1 ||
        api.size != sizeof(api) || !api.machineProfileCount || !api.machineProfileGetInfo) {
        if (error) *error = reason.empty() ? L"Profile inventory unavailable." : wide(reason);
        return false;
    }
    bool complete = true;
    const auto count = api.machineProfileCount();
    for (size_t index = 0; index < count; ++index) {
        kiki_machine_profile_info_t info{};
        info.struct_size = sizeof(info);
        if (api.machineProfileGetInfo(index, &info) != KIKI_STATUS_OK ||
            !info.profile_id_utf8 || !info.game_version_utf8 || !info.game_dir_name_utf8) {
            complete = false;
            continue;
        }
        if (const auto *platform = linked::find(info.platform))
            profiles->push_back({wide(info.profile_id_utf8), wide(info.game_version_utf8),
                                 wide(info.game_dir_name_utf8), wide(std::string(platform->name))});
    }
    if (!complete || profiles->empty()) {
        if (error) *error = L"Incomplete runtime profile inventory.";
        return false;
    }
    return true;
}

bool probeRuntimeMachineProfileIds(const std::wstring &runtimePath,
                                   std::vector<std::wstring> *profileIds,
                                   std::wstring *error) {
    if (profileIds) profileIds->clear();
    if (runtimePath.empty()) {
        if (error) *error = L"No runtime DLL is configured.";
        return false;
    }

    engine::Engine host;
    std::string reason;
    bool ok = host.load(runtimePath, reason);
    if (ok && profileIds) {
        for (const auto& machine : host.catalog()) profileIds->push_back(wide(machine.id));
    } else if (!ok && error) *error = wide(reason);
    return ok;
}

std::shared_ptr<const MachineProfiles> runtimeMachineProfiles(const std::wstring &runtimePath) {
    // The startup probe checks file presence only. Read the catalog on demand
    // and reuse it across table selections until the selected DLL changes.
    static const auto empty = std::make_shared<const MachineProfiles>();
    WIN32_FILE_ATTRIBUTE_DATA file{};
    if (runtimePath.empty() || !GetFileAttributesExW(runtimePath.c_str(), GetFileExInfoStandard, &file))
        return empty;
    static std::mutex mutex;
    static std::wstring path;
    static WIN32_FILE_ATTRIBUTE_DATA previous{};
    static std::shared_ptr<const MachineProfiles> cached;
    const std::lock_guard<std::mutex> lock(mutex);
    if (cached && runtimePath == path && file.nFileSizeLow == previous.nFileSizeLow &&
        file.nFileSizeHigh == previous.nFileSizeHigh &&
        CompareFileTime(&file.ftLastWriteTime, &previous.ftLastWriteTime) == 0)
        return cached;
    auto profiles = std::make_shared<MachineProfiles>();
    // Existing launch lookups can still use valid entries from a partial
    // snapshot. Download badges require a complete inventory.
    if (!probeRuntimeProfiles(runtimePath, profiles.get(), nullptr)) return profiles;
    path = runtimePath;
    previous = file;
    cached = profiles;
    return cached;
}

}  // namespace kiki::native
