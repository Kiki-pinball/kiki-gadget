#pragma once
#include <string>
#include <windows.h>

namespace kiki::native::windows_startup {
inline constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
inline constexpr wchar_t kValueName[] = L"Kiki Gadget";
struct State {
    bool enabled = false, minimized = false;
};
std::wstring command(const std::wstring &executable, bool minimized);
// Registry state is authoritative, rather than a second preference that can drift.
// Tests supply an isolated HKCU subkey; production always uses kRunKey.
bool read(State *state, std::wstring *error, const wchar_t *subkey = kRunKey);
bool write(const State &state, const std::wstring &executable, std::wstring *error,
           const wchar_t *subkey = kRunKey);
} // namespace kiki::native::windows_startup
