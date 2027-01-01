#pragma once
#include <cstdint>
#include <filesystem>
#include <cwctype>
#include <string>

namespace kiki::native::vpx_next_step {
// Resolve directory links too: downloads must never write into the ROM tree.
inline bool separateTableFolder(const std::wstring &table, const std::wstring &rom) {
    if (table.empty() || rom.empty()) return false;
    std::error_code error;
    auto destination = std::filesystem::weakly_canonical(table, error);
    if (error) return false;
    auto source = std::filesystem::weakly_canonical(rom, error);
    if (error) return false;
    auto fold = [](std::wstring text) {
        for (auto &c : text) c = static_cast<wchar_t>(std::towlower(c));
        return text;
    };
    auto d = destination.begin();
    for (auto r = source.begin(); r != source.end(); ++r, ++d) {
        if (d == destination.end() || fold(d->wstring()) != fold(r->wstring())) return true;
    }
    return false;
}
struct Step {
    const wchar_t *label;
    const wchar_t *message;
    bool install;
};
inline Step describe(bool hasGame, bool kiki, bool hasTable, bool ready,
                     bool editorBypass, bool unknown, bool checking, bool romReady = false) {
    if (!hasGame) return {L"Launch in VPX", L"Select a game to continue", false};
    if (!hasTable) return kiki
        ? Step{L"Install a VPX table", L"Choose a .vpx playfield for this ROM", true}
        : Step{L"Select .VPX Table", L"Next step: choose a VPX table", false};
    if (unknown && !editorBypass && (checking || !ready)) return {
        checking ? L"Checking table..." : L"Choose table type",
        checking ? L"Checking the installed table" : L"Next step: choose the table type", false};
    if (editorBypass) return {L"Launch in VPX", L"Opens the table in the VPX editor", false};
    if (kiki && !ready) return {L"Set up & launch in VPX", romReady
        ? L"Create missing table settings and play" : L"Choose the matching ROM to play", false};
    return {L"Launch in VPX", L"Continue with Visual Pinball", false};
}
inline constexpr std::uint64_t pulseDuration = 4800;
// Four gentle cycles, followed by a permanent stop. No idle animation.
inline int pulseLevel(std::uint64_t elapsed) {
    if (elapsed >= pulseDuration) return 0;
    const auto phase = elapsed % 1200;
    return static_cast<int>(phase < 600 ? phase / 30 : (1200 - phase) / 30);
}
} // namespace kiki::native::vpx_next_step
