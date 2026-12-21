#pragma once

#include "platform/windows/style/SetupSurface.h"

namespace kiki::native::ic_player_window {
inline constexpr int kMinimumWidth = 568;
inline constexpr int kMinimumHeight = 496;
inline constexpr int kPlayerRowHeight = 86;

inline constexpr int avatarButtonWidth = 182;
inline constexpr int avatarButtonGap = 12;
inline constexpr int colorWidth = 148;
inline constexpr int avatarFieldGap = 12;

struct LayoutMetrics {
    bool wrapActions;
    int profileRow, fieldHeight, loginRow, previewSize;
    bool singleRowPreview;
    int avatarWidth;
    int hintTop, hintHeight, listTop, listBottom, actions, profileActions, status;
    int loginHeading, uuid, code, details;
};

inline constexpr LayoutMetrics layoutMetrics(int width, int height, bool overridden = false) {
    constexpr int top = ui_style::setup::headerHeight, gap = ui_style::space::medium;
    constexpr int button = ui_style::surface_style::dialog::actionHeight;
    const bool compact = height < 572, wrap = width < 900;
    const int row = compact ? 68 : 80, loginRow = compact ? 40 : 50;
    const int hint = top + button + gap, lines = width < 760 ? 36 : 22;
    const int actions = height - ui_style::surface_style::dialog::footer;
    const int profile = actions - (wrap ? button + gap : 0);
    const int heading = top + 2*row + (compact ? 0 : 4), uuid = heading + (compact ? 32 : 38);
    // In a narrow editor the preview sits beside the name only. The avatar
    // selector, download action and color then share the full second row.
    const bool singleRow = width < 720;
    const int preview = singleRow ? row - 4 : compact ? 100 : 128;
    const int avatar = width - 2*ui_style::surface_style::dialog::margin -
        (singleRow ? 0 : preview + 2*gap) - colorWidth - avatarFieldGap - avatarButtonWidth - avatarButtonGap;
    return {wrap, row, compact ? 32 : 38, loginRow, preview, singleRow, avatar,
            hint, lines, hint + lines + (overridden ? 36 : 0) + gap, profile - 46 - gap,
            actions, profile, actions - 48, heading, uuid, uuid + loginRow, uuid + 2*loginRow};
}
}  // namespace kiki::native::ic_player_window
