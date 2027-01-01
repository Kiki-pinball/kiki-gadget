#pragma once

#include "StartupPresentation.h"
#include "platform/windows/style/SetupSurface.h"

namespace kiki::gadget_app::startup_presentation {

namespace setup = native::ui_style::setup;
using native::ui_style::Surface2D;
using setup::Mark;

inline void paintLoading(Surface2D &s, const setup::Colors &c, float w, float h) {
    const auto b = layout(w, h);
    const float width = b.right - b.left;
    setup::tile(s, Mark::Pinball, b.centerX, b.centerY-58, c, 60);
    s.text(b.centerX, b.centerY+7, L"Getting your games ready", 28, c.text, true,
           DWRITE_TEXT_ALIGNMENT_CENTER, width);
    s.text(b.centerX, b.centerY+44, L"Loading your library and checking your setup.", 16, c.muted,
           false, DWRITE_TEXT_ALIGNMENT_CENTER, width);
    for (int i = -1; i <= 1; ++i)
        s.ellipse(b.centerX+16*i-3, b.centerY+77, 6, 6, i == 0 ? c.accent : c.line);
}

inline void paintWelcome(Surface2D &s, const setup::Colors &c, int w, int h) {
    const auto b = welcome(w, h);
    const bool compact = h < 560;
    setup::tile(s, Mark::Pinball, w/2.f, b.top+(compact ? 24 : 30), c, compact ? 48 : 60);
    s.text(w/2.f, b.listTop-(compact ? 28 : 34), L"Welcome to Kiki", 30, c.text, true,
           DWRITE_TEXT_ALIGNMENT_CENTER, b.width);
    s.box(b.left, b.listTop, b.width, 3*b.rowHeight, c.well, native::ui_style::card::corner, c.line);
    const auto row = [&](int index, Mark icon, const wchar_t *title, const wchar_t *detail) {
        const float x = b.left+64, right = b.left+b.width-20;
        const float y = b.listTop + index*b.rowHeight, cy = y+b.rowHeight/2.f;
        if (index) s.line(x, y, right, y, c.line, 1);
        setup::mark(s, icon, b.left+32, cy, c.accent, c.well);
        s.text(x, cy-11, title, 16, c.text, true, DWRITE_TEXT_ALIGNMENT_LEADING, right-x);
        s.text(x, cy+11, detail, 14, c.muted, false, DWRITE_TEXT_ALIGNMENT_LEADING, right-x, 12);
    };
    row(0, Mark::Monitor, L"Visual Pinball", L"Use an existing installation or install VPX 10.9.");
    row(1, Mark::Support, L"Kiki support", L"Check the plugin and runtime and install them if needed.");
    row(2, Mark::Folder, L"Game folders", L"Keep files with each table or change folders using the gear.");
}

inline void paintRepair(Surface2D &s, const setup::Colors &c, const Repair &r) {
    const float left = r.left, y = r.top, w = r.width;
    s.box(left, y, w, r.height, c.well, native::ui_style::card::corner, c.line);
    setup::tile(s, Mark::Warning, left+42, y+42, c, 44);
    s.text(left+80, y+31, L"Your saved setup needs attention", 21, c.text, true,
           DWRITE_TEXT_ALIGNMENT_LEADING, w-100, 16);
    s.text(left+80, y+57, L"Review your Visual Pinball installation and Kiki support files.", 15, c.muted,
           false, DWRITE_TEXT_ALIGNMENT_LEADING, w-100, 12);
    if (r.lines.front().empty()) return;
    s.line(left+22, y+80, left+w-22, y+80, c.line, 1);
    float cy = y+103;
    for (const auto line : r.lines) {
        if (line.empty()) break;
        s.text(left+24, cy, line, 14, c.text, false, DWRITE_TEXT_ALIGNMENT_LEADING, w-48, 13);
        cy += 22;
    }
}

} // namespace kiki::gadget_app::startup_presentation
