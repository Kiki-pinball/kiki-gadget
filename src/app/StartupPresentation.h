#pragma once

#include "SetupReadiness.h"
#include <algorithm>
#include <array>
#include <string_view>

namespace kiki::gadget_app::startup_presentation {

inline bool visible(bool loadingLibrary, SetupReadiness setup) {
    return loadingLibrary || setup == SetupReadiness::Checking;
}

struct SetupActions {
    int setupX, settingsX, y;
    static constexpr int setupWidth = 206, libraryWidth = 164, settingsWidth = 44, gap = 12, height = 44;
};

// Keep the actual HWNDs and the painted overview in one centred group.
struct Welcome {
    int left, top, width, listTop, rowHeight, actionsTop;
};

inline constexpr Welcome welcome(int width, int height) {
    const bool compact = height < 560;
    const int w = std::min(520, width - 72);
    const int intro = compact ? 100 : 124, rowHeight = compact ? 56 : 68;
    const int actions = intro + 3 * rowHeight + (compact ? 20 : 28);
    const int top = (height + 70 - actions - SetupActions::height) / 2;
    return {(width-w)/2, top, w, top+intro, rowHeight, top+actions};
}

inline constexpr SetupActions actionsAt(int width, int y) {
    using Row = SetupActions;
    const int left = (width - Row::setupWidth - Row::libraryWidth - Row::settingsWidth - 2*Row::gap) / 2;
    return {left, left + Row::setupWidth + Row::libraryWidth + 2*Row::gap, y};
}

inline constexpr SetupActions setupActions(int width, int height) {
    return actionsAt(width, welcome(width, height).actionsTop);
}

struct Repair {
    int left, top, width, height;
    SetupActions actions;
    std::array<std::wstring_view, 4> lines;
};

// The VPX status can end with the executable path. Keep it separate from
// both the problem description and the runtime probe's own diagnostic.
inline constexpr Repair repair(int width, int top, int bottom, std::wstring_view detail) {
    Repair r{};
    r.width = std::min(680, width-72);
    r.left = (width-r.width)/2;
    size_t count = 0;
    while (!detail.empty() && count < r.lines.size()) {
        const auto newline = detail.find_first_of(L"\r\n");
        const auto path = detail.find(L"  -  ");
        const auto end = std::min(newline, path);
        if (end) r.lines[count++] = detail.substr(0, end);
        if (end == std::wstring_view::npos) break;
        detail.remove_prefix(end + (end == path ? 5 : 1));
    }
    r.height = count ? 100+22*static_cast<int>(count) : 84;
    const int group = r.height + 24 + SetupActions::height;
    r.top = std::max(top, (top+bottom-group)/2);
    r.actions = actionsAt(width, r.top+r.height+24);
    return r;
}

struct Layout {
    float left, right, centerX, centerY;
};

// Center the loading group in the entire content area, below the title bar.
inline Layout layout(float width, float height) {
    const float contentTop = 70.0f;
    const float textWidth = std::min(640.0f, std::max(0.0f, width - 72.0f));
    return {(width - textWidth) / 2, (width + textWidth) / 2,
            width / 2, (contentTop + height) / 2};
}

}  // namespace kiki::gadget_app::startup_presentation
