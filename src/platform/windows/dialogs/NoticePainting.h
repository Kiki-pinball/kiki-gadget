#pragma once

#include "SetupNotice.h"

namespace kiki::native::notice::painting {

inline void layoutSetup(UINT dpi, const RECT &b, HWND cross, HWND body, HWND accept, HWND decline) {
    const auto px = [&](int n) { return dpi_scaling::pixels(dpi, n); };
    if (cross) MoveWindow(cross, b.right-px(58), px(27), px(34), px(34), TRUE);
    MoveWindow(body, px(38), px(100), b.right-px(76), b.bottom-px(200), TRUE);
    const int right = b.right-px(24), top = b.bottom-px(68);
    const int action = std::min(px(decline ? 172 : 116), int(b.right-px(164)));
    MoveWindow(accept, right-action, top, action, px(44), TRUE);
    if (decline) MoveWindow(decline, right-action-px(116), top, px(104), px(44), TRUE);
}

inline void frame(ui_style::Surface2D &s, const ui_style::surface_style::Colors &c,
                  float w, float h, std::wstring_view title, UINT icon, bool canClose,
                  const SetupNotice *setup, bool introduction) {
    if (setup) {
        s.clear(c.bottom);
        ui_style::setup::header(s, w, c, setup->mark, title, setup->subtitle, canClose ? 68 : 24);
        s.box(24, 88, w-48, h-176, c.well, ui_style::card::corner, c.line);
        return;
    }
    s.background(w, h, c);
    if (introduction) {
        ui_style::setup::tile(s, ui_style::setup::Mark::Pinball, 41, 33, c, 38);
        s.text(72, 33, title, ui_style::surface_style::launchpad::heading, c.text, true,
               DWRITE_TEXT_ALIGNMENT_LEADING, w-132, 16);
        s.box(22, 65, w-44, h-153, c.well, ui_style::card::corner, c.line);
        return;
    }
    const auto ink = icon == MB_ICONERROR ? c.red : icon == MB_ICONWARNING ? c.snooze : c.accent;
    s.box(24, 18, 30, 30, tool_theme::blendColor(c.top, ink, 14, 100), 10);
    if (icon == MB_ICONERROR) {
        s.line(34, 28, 44, 38, ink, 2.3f);
        s.line(44, 28, 34, 38, ink, 2.3f);
    } else {
        const auto symbol = icon == MB_ICONQUESTION ? L"?" : icon == MB_ICONWARNING ? L"!" : L"i";
        s.text(39, 33, symbol, 19, ink, true, DWRITE_TEXT_ALIGNMENT_CENTER);
    }
    s.text(64, 32, title, 20, c.text, true, DWRITE_TEXT_ALIGNMENT_LEADING, w-(canClose ? 123 : 85));
    s.box(22, 65, w-44, h-153, c.well, 11, c.line);
}

// Native buttons paint in local coordinates. Continue the frame's gradient
// under their transparent corners, including the idle close button.
inline void backdrop(ui_style::Surface2D &s, ID2D1RenderTarget &target, HWND child,
                     float scale, const ui_style::surface_style::Colors &c) {
    const auto owner = GetParent(child);
    RECT client{};
    GetClientRect(owner, &client);
    POINT at{};
    MapWindowPoints(child, owner, &at, 1);
    D2D1_MATRIX_3X2_F original{};
    target.GetTransform(&original);
    target.SetTransform(original * D2D1::Matrix3x2F::Translation(-at.x, -at.y));
    s.background(client.right/scale, client.bottom/scale, c);
    target.SetTransform(original);
}

inline void button(ui_style::Surface2D &s, const ui_style::surface_style::Colors &c,
                   float w, const wchar_t *label, bool primary, bool active, bool focus, bool setup) {
    if (setup) s.clear(label ? c.bottom : c.top);
    if (!label) {
        if (active) s.box(0, 0, w, w, c.group, 8);
        s.line(11, 11, 23, 23, c.text);
        s.line(23, 11, 11, 23, c.text);
        return;
    }
    if (*label == L'&') ++label;
    const auto fill = primary ? c.accent : c.button;
    const auto ink = primary ? c.well : c.text;
    if (setup) {
        const auto face = ui_style::surface_style::actionFill(fill, ink, active);
        s.box(.5f, .5f, w-1, 43, face, ui_style::surface_style::actionCorner, primary ? face : c.line);
        s.text(w/2, 22, label, ui_style::surface_style::secondary, ink, primary, DWRITE_TEXT_ALIGNMENT_CENTER, w-8, 11);
    } else {
        s.action(1, 1, w-2, label, fill, primary ? fill : c.line, ink, active, 0, 42);
    }
    if (focus) s.line(w/2-13, 35, w/2+13, 35, primary ? c.well : c.accent, 2);
}

} // namespace kiki::native::notice::painting
