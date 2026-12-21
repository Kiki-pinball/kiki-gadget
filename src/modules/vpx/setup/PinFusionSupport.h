#pragma once
#include "modules/updates/installation/IniFileDetail.h"
#include <charconv>

namespace kiki::native::pinfusion {
namespace ini = maintenance::detail;

inline std::string value(const std::wstring &path, const std::string &section,
                         const std::string &key) {
    std::string bytes;
    return ini::readSmallFile(path, &bytes, nullptr) ? ini::locate(bytes, section, key).rawValue : "";
}

inline std::string setting(const std::wstring &tableIni, const std::wstring &globalIni,
                           const std::string &key) {
    auto result = value(tableIni, "Plugin.PinFusion", key);
    return result.empty() ? value(globalIni, "Plugin.PinFusion", key) : result;
}

inline bool topperRendererAvailable(const std::wstring &vpxExecutable,
                                     const std::wstring &tableIni, const std::wstring &globalIni) {
    const auto plugin = std::filesystem::path(vpxExecutable).parent_path() / L"plugins/kiki";
    auto library = value((plugin / L"plugin.cfg").wstring(), "libraries", "windows.x64");
    if (library.size() >= 2 && library.front() == '"' && library.back() == '"')
        library = library.substr(1, library.size() - 2);
    const auto file = std::filesystem::path(wide(library));
    auto enabled = value(tableIni, "Plugin.Kiki", "Enable");
    if (enabled.empty()) enabled = value(globalIni, "Plugin.Kiki", "Enable");
    return !library.empty() && file == file.filename() &&
        regularFile((plugin / file).wstring()) && enabled == "1";
}

// Best-effort advice only, never launch permission. Pin-Fusion owns game readiness.
inline std::wstring installationAdvisory(const std::wstring &vpxExecutable,
                                        const std::wstring &tableIni,
                                        const std::wstring &globalIni) {
    namespace fs = std::filesystem;
    const auto root = fs::path(vpxExecutable).parent_path();
    const auto plugin = root / L"plugins/pinfusion";
    auto library = value((plugin / L"plugin.cfg").wstring(), "libraries", "windows.x64");
    if (library.size() >= 2 && library.front() == '"' && library.back() == '"')
        library = library.substr(1, library.size() - 2);
    const auto file = fs::path(wide(library));
    if (library.empty() || file != file.filename() || !regularFile((plugin / file).wstring()))
        return L"Gadget could not verify Pin-Fusion's plugin in this VPX folder. If the game does not start, check its setup in Pin-Fusion Companion.";
    const auto enabled = setting(tableIni, globalIni, "Enable");
    if (enabled != "1")
        return L"Pin-Fusion is not explicitly enabled in the settings Gadget can read. If the game does not start, check VPX's Plugin settings or Pin-Fusion Companion.";
    const auto override = setting(tableIni, globalIni, "RuntimePath");
    const auto runtime = override.empty() ? plugin / L"libpf_runtime.dll" : fs::path(wide(override));
    // A relative override is resolved by the Windows loader, not guessed here.
    if (runtime.is_absolute() && !regularFile(runtime.wstring()))
        return L"Gadget could not find Pin-Fusion's configured runtime file. If the game does not start, check its setup in Pin-Fusion Companion.";
    return {};
}

struct DisplayField { const char *key; const wchar_t *label; int minimum; int maximum; int initial; };
inline constexpr DisplayField displayFields[] = {
    {"DisplayOutput", L"Display output", 0, 1, 1},
    {"DisplayMode", L"Display mode", 0, 1, 0},
    {"DisplayWidth", L"Window width", 64, 32767, 1280},
    {"DisplayHeight", L"Window height", 64, 32767, 720},
    {"DisplayX", L"Horizontal offset from selected monitor", -32767, 32767, 0},
    {"DisplayY", L"Vertical offset from selected monitor", -32767, 32767, 0},
    {"DisplayOnTop", L"Always on top", 0, 1, 0},
};

inline bool validDisplayValue(const DisplayField &field, const std::string &text) {
    int number = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), number);
    return parsed.ec == std::errc() && parsed.ptr == text.data() + text.size() &&
        number >= field.minimum && number <= field.maximum;
}

// Only documented presentation keys can be written. Preserve all other bytes.
inline bool saveDisplayValue(const std::wstring &path, const std::string &key,
                             const std::string &text, std::wstring *error) {
    bool valid = key == "DisplayMonitorId" && !text.empty() && text.size() < 256 &&
        text.find_first_of("\r\n\0", 0, 3) == std::string::npos;
    for (const auto &field : displayFields)
        if (key == field.key) valid = validDisplayValue(field, text);
    if (!valid) { if (error) *error = L"Invalid Pin-Fusion display setting."; return false; }
    std::string bytes;
    if (regularFile(path) && !ini::readSmallFile(path, &bytes, error)) return false;
    const auto newline = ini::newlineOf(bytes);
    const auto found = ini::locate(bytes, "Plugin.PinFusion", key);
    ini::spliceSetting(&bytes, found, "Plugin.PinFusion", key + " = " + text + newline, newline);
    return ini::writeReplacement(path, bytes, error);
}
} // namespace kiki::native::pinfusion
