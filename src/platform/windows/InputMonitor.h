#pragma once

#include "modules/launchpad/controls/InputBinding.h"
#include <windows.h>
#include <mmsystem.h>
#include <array>
#include <functional>
#include <cstring>
#include <optional>

namespace kiki::native::bindings {

// All callbacks run on the UI thread. Capture applies to every Gadget window.
inline std::function<void(Input)> captureConsumer;
inline bool capturing() { return static_cast<bool>(captureConsumer); }

inline std::wstring label(const std::wstring &encoded) {
    const Input input = decode(encoded);
    if (!input.code) return L"Not assigned";
    if (input.kind == L'J')
        return L"Controller " + std::to_wstring(input.device + 1) +
            L" / Button " + std::to_wstring(input.code);
    std::wstring prefix;
    if (input.modifiers & 1) prefix += L"Ctrl + ";
    if (input.modifiers & 2) prefix += L"Alt + ";
    if (input.modifiers & 4) prefix += L"Shift + ";
    if (input.modifiers & 8) prefix += L"Win + ";
    LONG scan = static_cast<LONG>(MapVirtualKeyW(input.code, MAPVK_VK_TO_VSC)) << 16;
    if (input.code == VK_LEFT || input.code == VK_RIGHT || input.code == VK_UP ||
        input.code == VK_DOWN || input.code == VK_INSERT || input.code == VK_DELETE ||
        input.code == VK_HOME || input.code == VK_END || input.code == VK_PRIOR ||
        input.code == VK_NEXT || input.code == VK_RCONTROL || input.code == VK_RMENU)
        scan |= 1 << 24;
    wchar_t name[128]{};
    if (GetKeyNameTextW(scan, name, 128)) return prefix + name;
    return prefix + L"Key " + std::to_wstring(input.code);
}

class InputMonitor {
public:
    ~InputMonitor() { stop(); if (winmm_) FreeLibrary(winmm_); }
    InputMonitor() = default;
    InputMonitor(const InputMonitor &) = delete;
    InputMonitor &operator=(const InputMonitor &) = delete;
    bool start(HWND window) {
        if (registered_) return true;
        const RAWINPUTDEVICE keyboard{1, 6, RIDEV_INPUTSINK, window};
        registered_ = RegisterRawInputDevices(&keyboard, 1, sizeof(keyboard)) != FALSE;
        for (unsigned key = 0; key < held_.size(); ++key)
            held_[key] = (GetAsyncKeyState(key) & 0x8000) != 0;
        return registered_;
    }
    void stop() {
        if (registered_) {
            const RAWINPUTDEVICE keyboard{1, 6, RIDEV_REMOVE, nullptr};
            RegisterRawInputDevices(&keyboard, 1, sizeof(keyboard));
            registered_ = false;
        }
    }
    std::optional<Input> read(HRAWINPUT handle) {
        RAWINPUT raw{};
        UINT bytes = sizeof(raw);
        if (GetRawInputData(handle, RID_INPUT, &raw, &bytes, sizeof(RAWINPUTHEADER)) == UINT(-1) ||
            raw.header.dwType != RIM_TYPEKEYBOARD) return {};
        unsigned key = raw.data.keyboard.VKey;
        if (key >= held_.size()) return {};
        if (key == VK_SHIFT) key = MapVirtualKeyW(raw.data.keyboard.MakeCode, MAPVK_VSC_TO_VK_EX);
        if (key == VK_CONTROL) key = raw.data.keyboard.Flags & RI_KEY_E0 ? VK_RCONTROL : VK_LCONTROL;
        if (key == VK_MENU) key = raw.data.keyboard.Flags & RI_KEY_E0 ? VK_RMENU : VK_LMENU;
        unsigned modifiers = 0;
        if (GetAsyncKeyState(VK_CONTROL) & 0x8000) modifiers |= 1;
        if (GetAsyncKeyState(VK_MENU) & 0x8000) modifiers |= 2;
        if (GetAsyncKeyState(VK_SHIFT) & 0x8000) modifiers |= 4;
        if ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) modifiers |= 8;
        if (key == VK_LCONTROL || key == VK_RCONTROL) modifiers &= ~1u;
        if (key == VK_LMENU || key == VK_RMENU) modifiers &= ~2u;
        if (key == VK_LSHIFT || key == VK_RSHIFT) modifiers &= ~4u;
        if (key == VK_LWIN || key == VK_RWIN) modifiers &= ~8u;
        return onKey(key, !(raw.data.keyboard.Flags & RI_KEY_BREAK), modifiers, capturing());
    }
    std::optional<Input> onKey(unsigned key, bool down, unsigned modifiers, bool captureActive) {
        if (key >= held_.size() || !key) return {};
        const bool first = down && !held_[key];
        const bool wasHeld = held_[key];
        held_[key] = down;
        const bool modifier = key == VK_LCONTROL || key == VK_RCONTROL ||
            key == VK_LMENU || key == VK_RMENU || key == VK_LSHIFT || key == VK_RSHIFT ||
            key == VK_LWIN || key == VK_RWIN;
        // A modifier alone is captured on release, leaving time for a chord.
        if (captureActive && modifier) { if (down || !wasHeld) return {}; }
        else if (!first) return {};
        return Input{L'K', 0, key, modifiers};
    }
    void pollControllers(const std::function<void(Input)> &consume) {
        if (!winmm_) {
            winmm_ = LoadLibraryExW(L"winmm.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (winmm_) {
                const auto address = GetProcAddress(winmm_, "joyGetPosEx");
                static_assert(sizeof(position_) == sizeof(address));
                std::memcpy(&position_, &address, sizeof(position_));
            }
        }
        if (!position_) return;
        const ULONGLONG now = GetTickCount64();
        for (unsigned device = 0; device < buttons_.size(); ++device) {
            if (now < retryAt_[device]) continue;
            JOYINFOEX info{};
            info.dwSize = sizeof(info);
            info.dwFlags = JOY_RETURNBUTTONS;
            if (position_(device, &info) != JOYERR_NOERROR) {
                connected_[device] = false;
                retryAt_[device] = now + 2000;
                continue;
            }
            const DWORD pressed = connected_[device] ? info.dwButtons & ~buttons_[device] : 0;
            connected_[device] = true;
            buttons_[device] = info.dwButtons;
            for (unsigned bit = 0; bit < 32; ++bit)
                if (pressed & (DWORD(1) << bit)) consume({L'J', device, bit + 1, 0});
        }
    }
private:
    using Position = MMRESULT(WINAPI *)(UINT, LPJOYINFOEX);
    HMODULE winmm_ = nullptr;
    Position position_ = nullptr;
    bool registered_ = false;
    std::array<bool, 256> held_{};
    std::array<DWORD, 16> buttons_{};
    std::array<bool, 16> connected_{};
    std::array<ULONGLONG, 16> retryAt_{};
};

// Modal capture uses the main window's existing raw input registration.
bool capture(HWND owner, bool gamepad, std::wstring *binding);

} // namespace kiki::native::bindings
