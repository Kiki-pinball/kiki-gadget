#pragma once

#include <windows.h>
#include <string>

namespace kiki::native::workbench {

// The Windows VPX plugin publishes a timestamp only on successful pairing.
// Each Gadget configuration acknowledges it independently, including when
// login is already on, so a later manual opt-out survives restarts.
inline ULONGLONG latestVpxPairing(const std::wstring &ini) {
    wchar_t value[32]{};
    if (ini.empty() || !GetPrivateProfileStringW(L"IC", L"VpxPairing", L"", value, 32, ini.c_str())) return 0;
    wchar_t *end = nullptr;
    const auto stamp = std::wcstoull(value, &end, 10);
    return *end || std::to_wstring(stamp) != value ? 0 : stamp;
}

enum class PairingUpdate { Unchanged, Enabled, Failed };

inline PairingUpdate applyVpxPairing(const std::wstring &ini, bool &enabled, ULONGLONG stamp) {
    if (!stamp) return PairingUpdate::Unchanged;
    constexpr auto section = L"workbench";
    constexpr auto key = L"last_vpx_pairing";
    wchar_t previous[32]{};
    GetPrivateProfileStringW(section, key, L"", previous, 32, ini.c_str());
    const auto current = std::to_wstring(stamp);
    if (current == previous) return PairingUpdate::Unchanged;
    // Persist only these keys. A failed save must leave the event retryable.
    if (!WritePrivateProfileStringW(section, L"insider_connected_enabled", L"1", ini.c_str()) ||
        !WritePrivateProfileStringW(section, key, current.c_str(), ini.c_str()))
        return PairingUpdate::Failed;
    enabled = true;
    return PairingUpdate::Enabled;
}

} // namespace kiki::native::workbench
