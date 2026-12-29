#pragma once

#include <array>
#include <cwctype>
#include <sstream>
#include <string>
#include "DisplayAction.h"

namespace kiki::native::bindings {

inline constexpr size_t kInvitePlayers = 8;
inline constexpr size_t kActionCount = 9;
inline constexpr std::array<const wchar_t *, kActionCount> kActionNames{
    L"Player Login", L"Player key 2", L"Player key 3", L"Player key 4",
    L"Scale display", L"Rotate display",
    L"Scale display (alternate)", L"Rotate display (alternate)", L"Invite players"};
inline constexpr std::array<const wchar_t *, kActionCount> kActionIds{
    L"ic_player_1", L"ic_player_2", L"ic_player_3", L"ic_player_4",
    L"scale_display", L"rotate_display", L"scale_display_alternate", L"rotate_display_alternate", L"ic_invite_players"};

struct Input {
    wchar_t kind = L'K';
    unsigned device = 0; // Windows joystick slot, zero based
    unsigned code = 0;
    unsigned modifiers = 0; // Ctrl, Alt, Shift, Win
    bool operator==(const Input &other) const {
        return kind == other.kind && device == other.device &&
            code == other.code && modifiers == other.modifiers;
    }
};

inline std::wstring encode(const Input &input) {
    if (!input.code) return {};
    return std::wstring(1, input.kind) + L":" +
        std::to_wstring(input.device) + L":" + std::to_wstring(input.code) +
        L":" + std::to_wstring(input.modifiers);
}

inline Input decode(const std::wstring &text) {
    if (text.empty()) return {};
    // Read the pre-0.170 single-key setting without changing its meaning.
    if (text.size() == 1 && std::iswalnum(text[0]))
        return {L'K', 0, static_cast<unsigned>(std::towupper(text[0])), 0};
    if (text[0] == L'F' || text[0] == L'f') {
        std::wistringstream value(text.substr(1));
        unsigned number = 0;
        if ((value >> number) && value.eof() && number >= 1 && number <= 24)
            return {L'K', 0, 111 + number, 0};
    }
    Input input;
    wchar_t a = 0, b = 0, c = 0;
    std::wistringstream value(text);
    if (!(value >> input.kind >> a >> input.device >> b >> input.code >> c >> input.modifiers) ||
        !value.eof() || a != L':' || b != L':' || c != L':' ||
        !input.code || input.modifiers > 15) return {};
    if (input.kind == L'K' && input.device == 0 && input.code < 255) return input;
    if (input.kind == L'J' && input.device < 16 && input.code <= 32 && !input.modifiers)
        return input;
    return {};
}

inline bool conflicts(const std::wstring &a, const std::wstring &b) {
    const Input left = decode(a), right = decode(b);
    return left.code && right.code && left == right;
}

struct Assignment {
    std::wstring keyboard;
    std::wstring gamepad;
    std::wstring playerId;
    display_action::Action display;
};

// A pinned website shortcut must never follow a replacement cabinet owner.
// It stores only the paired profile ID, never a login code or a credential.
inline std::wstring websitePlayer(const std::wstring &uuid) {
    return uuid.empty() ? std::wstring() : L"ic:" + uuid;
}
inline bool isWebsitePlayer(const std::wstring &id) { return id.compare(0,3,L"ic:")==0; }

} // namespace kiki::native::bindings
