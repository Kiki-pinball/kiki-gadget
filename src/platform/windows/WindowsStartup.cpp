#include "WindowsStartup.h"
#include <filesystem>

namespace kiki::native::windows_startup {
namespace {
bool failure(std::wstring *error, LSTATUS code) {
    if (error)
        *error = L"Windows could not update the sign-in setting (error " + std::to_wstring(code) +
                 L"). Please try again.";
    return false;
}
constexpr wchar_t kMinimized[] = L" --start-minimized";
} // namespace
std::wstring command(const std::wstring &executable, bool minimized) {
    if (executable.empty() || executable.find_first_of(L"\"\r\n") != executable.npos ||
        !std::filesystem::path(executable).is_absolute())
        return {};
    auto result = L"\"" + executable + L"\"" + (minimized ? kMinimized : L"");
    // Windows documents a 260-character limit for Run command lines.
    return result.size() <= 260 ? result : L"";
}
bool read(State *state, std::wstring *error, const wchar_t *subkey) {
    if (!state)
        return failure(error, ERROR_INVALID_PARAMETER);
    *state = {};
    if (error)
        error->clear();
    wchar_t value[1024]{};
    DWORD bytes = sizeof(value);
    const auto result =
        RegGetValueW(HKEY_CURRENT_USER, subkey, kValueName, RRF_RT_REG_SZ, nullptr, value, &bytes);
    if (result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND)
        return true;
    if (result != ERROR_SUCCESS)
        return failure(error, result);
    const std::wstring text(value);
    state->enabled = !text.empty();
    const std::wstring suffix(kMinimized);
    state->minimized = text.size() >= suffix.size() &&
                       text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
    return true;
}
bool write(const State &state, const std::wstring &executable, std::wstring *error,
           const wchar_t *subkey) {
    if (error)
        error->clear();
    if (!state.enabled) {
        const auto result = RegDeleteKeyValueW(HKEY_CURRENT_USER, subkey, kValueName);
        return result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND ||
               result == ERROR_PATH_NOT_FOUND || failure(error, result);
    }
    const auto text = command(executable, state.minimized);
    if (text.empty()) {
        if (error)
            *error = L"Windows cannot start Gadget at sign-in from this path. Choose a shorter path.";
        return false;
    }
    HKEY key = nullptr;
    auto result = RegCreateKeyExW(HKEY_CURRENT_USER, subkey, 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                                  &key, nullptr);
    if (result != ERROR_SUCCESS)
        return failure(error, result);
    result =
        RegSetValueExW(key, kValueName, 0, REG_SZ, reinterpret_cast<const BYTE *>(text.c_str()),
                       static_cast<DWORD>((text.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    return result == ERROR_SUCCESS || failure(error, result);
}
} // namespace kiki::native::windows_startup
