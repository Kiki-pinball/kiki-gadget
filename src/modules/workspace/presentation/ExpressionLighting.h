#pragma once

#include <array>
#include <cstdint>
#include <cwchar>
#include <string_view>

namespace kiki::native::expression {

// First manual RGB lamp IDs, shared by revisions of the same cabinet.
// A mirrored pair uses one 23-pixel output. Direct strips drive each ring.
struct Panel {
    std::wstring_view model;
    unsigned speakers = 0;
    unsigned rails = 0;
    bool direct = false;
    std::wstring_view excludedRevision{};
    int ringSize() const { return direct ? 20 : 23; }
    bool hasRails() const { return rails || direct; }
};

inline const Panel *panelFor(std::wstring_view profile) {
    static constexpr Panel panels[] = {
        {L"DEADPOOL_LE", 220},
        {L"DUNGEONS_AND_DRAGONS_LE", 220},
        {L"DUNGEONS_AND_DRAGONS_PRO", 220},
        {L"JAMES_BOND_LE", 520},
        {L"JAMES_BOND_PRO", 520},
        {L"KING_KONG_PRO", 220, 600},
        {L"KING_KONG_LE", 220, 600, false, L"0.97.0"}, // This early inventory only has playfield lamps.
        {L"METALLICA_REMASTERED_LE", 220, 300},
        {L"JOHN_WICK_PRO", 220, 300},
#ifdef KIKI_CUSTOM_CATALOG
#include <kiki_host/ExpressionPanels.inc>
#endif
    };
    const auto slash = profile.find(L'/');
    const auto id = profile.substr(0, slash);
    for (const auto &panel : panels)
        if (id.size() == panel.model.size() &&
            !_wcsnicmp(id.data(), panel.model.data(), id.size())) {
            if (slash != profile.npos && !panel.excludedRevision.empty() &&
                profile.substr(slash + 1) == panel.excludedRevision) return nullptr;
            return &panel;
        }
    return nullptr;
}

struct Frame {
    std::array<std::uint32_t, 46> speakers{};
    std::array<std::uint32_t, 144> rails{};
    bool speakersLive = false, railsLive = false;
    enum class Source { Local, Unavailable, RemoteWithoutStrips } source = Source::Local;
    bool operator==(const Frame &) const = default;
};

inline std::uint32_t rgb(unsigned r, unsigned g, unsigned b) {
    return (r << 16) | (g << 8) | b;
}

inline Frame fromLamps(const Panel &panel, const std::array<std::uint8_t, 1024> &levels) {
    Frame frame;
    const auto pixel = [&](unsigned first) {
        return rgb(levels[first], levels[first + 1], levels[first + 2]);
    };
    for (unsigned i = 0; i < 23; ++i)
        frame.speakers[i] = frame.speakers[i + 23] = pixel(panel.speakers + 3*i);
    frame.speakersLive = true;
    if (panel.rails) {
        for (unsigned i = 0; i < 96; ++i) frame.rails[i] = pixel(panel.rails + 3*i);
        frame.railsLive = true;
    }
    return frame;
}

} // namespace kiki::native::expression
