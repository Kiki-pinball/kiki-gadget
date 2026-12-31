#pragma once

#include "InputBinding.h"
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <optional>

namespace kiki::native::bindings::vpx {

// The VPX plugin uses physical SDL scancodes. Gadget receives Windows
// virtual keys. Translate printable keys through the current keyboard layout.
inline unsigned virtualKey(unsigned scan) {
    static constexpr unsigned char letters[] = {
        0x1e,0x30,0x2e,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,0x32,
        0x31,0x18,0x19,0x10,0x13,0x1f,0x14,0x16,0x2f,0x11,0x2d,0x15,0x2c};
    static constexpr unsigned char punctuation[] = {
        0x0c,0x0d,0x1a,0x1b,0x2b,0,0x27,0x28,0x29,0x33,0x34,0x35};
    if (scan >= 4 && scan <= 29) return MapVirtualKeyW(letters[scan-4], MAPVK_VSC_TO_VK_EX);
    if (scan >= 30 && scan <= 39) return '0' + (scan-29)%10;
    if (scan >= 45 && scan <= 56) return MapVirtualKeyW(punctuation[scan-45], MAPVK_VSC_TO_VK_EX);
    if (scan >= 58 && scan <= 69) return VK_F1 + scan-58;
    if (scan >= 104 && scan <= 115) return VK_F13 + scan-104;
    if (scan >= 89 && scan <= 98) return VK_NUMPAD0 + (scan-88)%10;
    constexpr unsigned controls[] = {VK_RETURN,VK_ESCAPE,VK_BACK,VK_TAB,VK_SPACE};
    constexpr unsigned edit[] = {VK_SNAPSHOT,VK_SCROLL,VK_PAUSE,VK_INSERT,VK_HOME,VK_PRIOR,
        VK_DELETE,VK_END,VK_NEXT,VK_RIGHT,VK_LEFT,VK_DOWN,VK_UP,VK_NUMLOCK,VK_DIVIDE,
        VK_MULTIPLY,VK_SUBTRACT,VK_ADD};
    constexpr unsigned modifiers[] = {VK_LCONTROL,VK_LSHIFT,VK_LMENU,VK_LWIN,VK_RCONTROL,VK_RSHIFT,VK_RMENU,VK_RWIN};
    if (scan >= 40 && scan <= 44) return controls[scan-40];
    if (scan >= 70 && scan <= 87) return edit[scan-70];
    if (scan >= 224 && scan <= 231) return modifiers[scan-224];
    switch (scan) {
    case 57: return VK_CAPITAL;
    case 99: return VK_DECIMAL;
    case 100: return VK_OEM_102;
    case 101: return VK_APPS;
    case 127: return VK_VOLUME_MUTE;
    case 128: return VK_VOLUME_UP;
    case 129: return VK_VOLUME_DOWN;
    default: return 0;
    }
}

inline unsigned scancode(unsigned vk) {
    if (vk) for (unsigned i=4; i<=231; ++i) if (virtualKey(i)==vk) return i;
    return 0;
}

struct Shortcut {
    unsigned scan = 0, modifiers = 0, button = 0;
    std::wstring kind, uuid;
    bool assigned() const { return scan || button; }
    std::wstring text() const {
        if (!assigned()) return L"clear";
        return std::to_wstring(scan) + L" " + std::to_wstring(modifiers) + L" " +
            std::to_wstring(button) + L" " + kind + L" " + uuid;
    }
    bool valid(size_t slot) const {
        return slot < 4 && scan < 512 && modifiers <= 15 && button <= 512 &&
            (kind == L"ic" || kind == L"local" || (!slot && kind == L"default" && uuid == L"-")) &&
            !uuid.empty() && uuid.size() <= 36 &&
            uuid.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == std::wstring::npos;
    }
};

inline std::optional<Shortcut> read(const std::filesystem::path &ini, size_t slot) {
    if (!ini.is_absolute() || slot >= 4) return {};
    wchar_t value[128]{};
    if (GetPrivateProfileStringW(L"PlayerKeys", std::to_wstring(slot+1).c_str(), L"", value, 128, ini.c_str())) {
        if (std::wstring_view(value) == L"clear") return Shortcut{};
        std::wistringstream fields(value);
        Shortcut key;
        std::wstring extra;
        if (fields >> key.scan >> key.modifiers >> key.button >> key.kind >> key.uuid &&
            !(fields >> extra) && key.assigned() && key.valid(slot)) return key;
        return {};
    }
    // Existing VPX shortcuts stay valid until this slot gets an INI entry.
    std::wifstream file(ini.parent_path() / "player-keys.txt", std::ios::binary);
    std::wstring line;
    if (!std::getline(file, line) || line != L"KikiPlayerKeys1") return {};
    std::array<Shortcut,4> legacy{};
    while (std::getline(file, line)) {
        std::wistringstream fields(line);
        size_t n;
        Shortcut key;
        std::wstring extra;
        if (!(fields >> n >> key.scan >> key.kind >> key.uuid) || fields >> extra ||
            !n || n>4 || !key.scan || !key.valid(n-1) || key.kind == L"default" || legacy[n-1].scan) return {};
        for (const auto &other : legacy) if (other.scan == key.scan) return {};
        legacy[n-1] = key;
    }
    if (legacy[slot].assigned()) return legacy[slot];
    return {};
}

inline std::wstring write(const std::filesystem::path &ini, size_t slot, const Shortcut &key) {
    if (!ini.is_absolute() || slot >= 4) return L"VPX preferences are unavailable.";
    if (key.assigned()) {
        if (!key.valid(slot)) return L"Choose a valid IC player and shortcut.";
        for (size_t i=0; i<4; ++i) {
            if (i==slot) continue;
            const auto other = read(ini,i);
            if (other && ((key.scan && other->scan==key.scan && other->modifiers==key.modifiers) ||
                          (key.button && other->button==key.button)))
                return L"This shortcut already belongs to player key " + std::to_wstring(i+1) + L".";
        }
    }
    std::error_code ec;
    std::filesystem::create_directories(ini.parent_path(),ec);
    if (ec || !WritePrivateProfileStringW(L"PlayerKeys", std::to_wstring(slot+1).c_str(), key.text().c_str(), ini.c_str()))
        return L"Could not save IC shortcuts in VPX preferences.";
    return {};
}

} // namespace kiki::native::bindings::vpx
