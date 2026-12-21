#pragma once
#include "LinkedPlatforms.h"

#include <cstring>
#include <string>
#include <string_view>

namespace kiki::native {

// Match the platform default without issuing an override. The legacy ABI
// experimental bit on Dynarmic does not turn an automatic launch into a trial.
inline constexpr std::wstring_view platformCpuBackend(uint32_t platform) {
    const auto *selected = linked::find(platform);
    return selected ? selected->cpu : std::wstring_view{};
}

// Empty here denotes a legacy default. The host resolves the modern default
// from the profile before checking the configured and active identities.
struct RuntimeCpuBackendIdentity {
    std::wstring_view request;
    const char *name;
    const wchar_t *label;
    bool experimental;
};

inline const RuntimeCpuBackendIdentity *runtimeCpuBackendIdentity(std::wstring_view requested) {
    static constexpr RuntimeCpuBackendIdentity known[] = {
        {L"", "unicorn", L"Unicorn CPU", false},
        {L"unicorn", "unicorn", L"Unicorn CPU", false},
        {L"portable-c", "portable-c", L"Portable C CPU", true},
        {L"dynarmic", "dynarmic", L"Dynarmic CPU", true},
    };
    for (const auto &identity : known)
        if (identity.request == requested) return &identity;
    return nullptr;
}

// Only an explicit experimental request selects private-state/offline policy.
inline bool experimentalRuntimeCpuBackend(std::wstring_view requested) {
    const auto *identity = runtimeCpuBackendIdentity(requested);
    return identity && identity->experimental;
}

inline constexpr wchar_t kUnknownRuntimeCpuBackend[] =
    L"Unknown CPU backend. Clear the override to use the default for this platform.";

inline bool verifyRuntimeCpuBackend(
    decltype(&kiki_runtime_get_cpu_backend) query,
    kiki_runtime_t *runtime, std::wstring_view requested, bool loaded,
    kiki_runtime_cpu_backend_info_t *result, std::wstring *error,
    const RuntimeCpuBackendIdentity *provider = nullptr) {
    if (result) *result = {};
    const bool explicitSelection = !requested.empty();
    const auto *expected = provider ? provider : runtimeCpuBackendIdentity(requested);
    if (!expected) {
        if (error) *error = kUnknownRuntimeCpuBackend;
        return false;
    }
    if (!query) {
        if (!explicitSelection) return true;
        if (error) *error = L"This runtime cannot verify the requested CPU backend. Use a runtime with CPU selection support.";
        return false;
    }
    kiki_runtime_cpu_backend_info_t info{};
    info.struct_size = sizeof(info);
    const int32_t status = query(runtime, &info);
    if (status != KIKI_STATUS_OK) {
        if (error) *error = L"The runtime could not report its CPU backend (status " +
                            std::to_wstring(status) + L").";
        return false;
    }
    if (info.struct_size != sizeof(info) ||
        info.info_version != KIKI_RUNTIME_CPU_BACKEND_INFO_VERSION ||
        !std::memchr(info.selected_name_utf8, 0, sizeof(info.selected_name_utf8)) ||
        !std::memchr(info.active_name_utf8, 0, sizeof(info.active_name_utf8))) {
        if (error) *error = L"The runtime returned an incompatible CPU backend identity.";
        return false;
    }
    if (std::strcmp(info.selected_name_utf8, expected->name) != 0 ||
        std::strcmp(info.active_name_utf8, loaded ? expected->name : "") != 0 ||
        info.experimental != (expected->experimental ? 1u : 0u) ||
        info.native_diagnostics_available != (expected->experimental ? 0u : 1u)) {
        if (error) *error = L"The runtime did not confirm the requested CPU backend. The launch was stopped without fallback.";
        return false;
    }
    if (result) *result = info;
    return true;
}

inline bool configureRuntimeCpuBackend(
    decltype(&kiki_runtime_set_cpu_backend) configure,
    decltype(&kiki_runtime_get_cpu_backend) query,
    kiki_runtime_t *runtime, std::wstring_view requested,
    kiki_runtime_cpu_backend_info_t *result, std::wstring *error) {
    if (result) *result = {};
    const auto *identity = runtimeCpuBackendIdentity(requested);
    if (!identity) {
        if (error) *error = kUnknownRuntimeCpuBackend;
        return false;
    }
    if (!requested.empty()) {
        if (!configure || !query) {
            if (error) *error = L"This runtime does not support explicit CPU selection and verification. Use a runtime with both CPU backend exports; no fallback was started.";
            return false;
        }
        const int32_t status = configure(runtime, identity->name);
        if (status != KIKI_STATUS_OK) {
            // A missing Dynarmic backend is an incomplete normal Spike 2 build.
            // Keep the explicit request; never hide the packaging error by falling back.
            if (error) *error = L"The runtime rejected CPU backend selection (status " +
                                std::to_wstring(status) + L")." +
                                (identity->experimental
                                     ? std::wstring(L" This runtime may not include the ") +
                                           identity->label + L"; no fallback was started."
                                     : std::wstring());
            return false;
        }
    }
    return verifyRuntimeCpuBackend(query, runtime, requested, false, result, error);
}

}  // namespace kiki::native
