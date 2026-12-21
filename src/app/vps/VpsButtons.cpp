#include "VpsPanel.h"
#include <algorithm>
#include <cmath>

namespace kiki::gadget_app::vps_ui {

void symbol(Surface2D &s, Icon icon, float x, float y, COLORREF ink, COLORREF bg) {
    auto line = [&](float a, float b, float c, float d) { s.line(x+a, y+b, x+c, y+d, ink, 1.6f); };
    switch (icon) {
    case Icon::Check:
        line(-6, 0, -2, 4); line(-2, 4, 6, -4); break;
    case Icon::Close:
        line(-7, -7, 7, 7); line(7, -7, -7, 7); break;
    case Icon::Open:
        line(0, -5, 5, -5); line(5, -5, 5, 0); line(-1, 1, 5, -5);
        line(-3, -4, -5, -4); line(-5, -4, -5, 5); line(-5, 5, 4, 5); line(4, 5, 4, 3); break;
    case Icon::Search:
        s.ellipse(x-7, y-7, 11, 11, ink, 1.6f); line(3, 3, 7, 7); break;
    case Icon::Down:
        line(-5, -2, 0, 3); line(0, 3, 5, -2); break;
    case Icon::Back:
        line(3, -5, -2, 0); line(-2, 0, 3, 5); break;
    case Icon::Download:
        line(0, -7, 0, 3); line(-4, -1, 0, 3); line(0, 3, 4, -1);
        line(-7, 2, -7, 6); line(-7, 6, 7, 6); line(7, 6, 7, 2); break;
    case Icon::Filter:
        line(-7, -5, 7, -5); line(-4, 0, 4, 0); line(-2, 5, 2, 5); break;
    case Icon::Sort:
        line(-7, -5, 1, -5); line(-7, -1, -2, -1); line(-7, 3, -5, 3);
        line(5, -4, 5, 6); line(2, 3, 5, 6); line(8, 3, 5, 6); break;
    case Icon::Heart: {
        float a = 0, b = -2.5f;
        for (int i = 1; i <= 36; ++i) {
            const float t = i * 6.2831853f / 36;
            const float c = 8 * std::sin(t) * std::sin(t) * std::sin(t);
            const float d = -.47f * (13 * std::cos(t) - 5 * std::cos(2*t) - 2 * std::cos(3*t) - std::cos(4*t)) - 1;
            line(a, b, c, d); a = c; b = d;
        }
        break;
    }
    case Icon::Star: {
        float a = 0, b = -8;
        for (int i = 1; i <= 10; ++i) {
            const float t = i * .62831853f, radius = i % 2 ? 4.f : 8.f;
            const float c = radius * std::sin(t), d = -radius * std::cos(t);
            line(a, b, c, d); a = c; b = d;
        }
        break;
    }
    case Icon::Comment:
        s.box(x-7, y-6, 14, 11, bg, 3, ink);
        line(-4, 4, -4, 7); line(-4, 7, -1, 4); line(-4, -2, 4, -2); line(-4, 1, 1, 1); break;
    case Icon::Bell:
        s.ellipse(x-5, y-6, 10, 10, ink, 1.5f);
        s.box(x-6, y-1, 12, 7, bg);
        line(-5, -1, -7, 4); line(5, -1, 7, 4); line(-7, 4, 7, 4);
        line(0, -8, 0, -7); line(-1, 7, 1, 7); break;
    case Icon::Moon:
        s.ellipse(x-7, y-7, 14, 14, ink); s.ellipse(x-2, y-9, 12, 12, bg); break;
    case Icon::Expand:
        for (int n : {-1, 1}) for (int m : {-1, 1}) {
            line(6*n, 6*m, 2*n, 6*m); line(6*n, 6*m, 6*n, 2*m);
        }
        break;
    case Icon::Pencil:
        line(-6, 3, 4, -7); line(-3, 6, 7, -4); line(4, -7, 7, -4);
        line(-6, 3, -7, 7); line(-7, 7, -3, 6); break;
    case Icon::Copy:
        s.box(x-7, y-7, 10, 11, bg, 2, ink); s.box(x-3, y-4, 10, 11, bg, 2, ink); break;
    case Icon::None: break;
    }
}

void Panel::drawButton(Surface2D &s, int id, const Button &b) {
    const auto [x, y, w, h] = b.box;
    HWND child = control(id);
    const bool enabled = IsWindowEnabled(child);
    const bool hot = enabled && (hover == id || (SendMessageW(child, BM_GETSTATE, 0, 0) & BST_PUSHED));
    const bool link = b.look == Look::Link || b.look == Look::Plain || b.look == Look::Tool;
    const bool check = b.look == Look::Check;
    const bool picker = b.look == Look::Picker;
    const bool primary = b.look == Look::Primary && enabled;
    const float mid = y + h / 2.f;
    COLORREF fill = primary ? featured.fill : colors.group;
    COLORREF ink = !enabled ? colors.muted : primary ? featured.text :
                   b.look == Look::Link && !hot ? colors.accent : colors.text;
    const auto edge = hot || b.look == Look::Outline ? colors.accent : colors.line;
    if (b.look == Look::Picture) {
        s.box(x, y, w, h, colors.selected, 8, edge);
        return;
    }
    if (!link && !check) {
        fill = style::actionFill(fill, ink, hot);
        s.box(x+.5f, y+.5f, w-1, h-1, fill, style::actionCorner, primary ? fill : edge);
    } else if (hot && b.look == Look::Tool) s.box(x, y, w, h, fill, 7);
    if (b.look == Look::Tool) {
        symbol(s, b.icon, x+w/2.f, mid, hot ? colors.accent : ink, fill);
        return;
    }
    if (check) {
        const bool on = SendMessageW(child, BM_GETCHECK, 0, 0) == BST_CHECKED;
        s.box(x+1, mid-9, 18, 18, on ? colors.accent : colors.well, 4, hot ? ink : colors.accent);
        if (on) symbol(s, Icon::Check, x+10, mid, colors.well, colors.accent);
    }
    const int prefix = check ? 28 : b.icon != Icon::None ? 25 : 0;
    const int suffix = b.suffix != Icon::None ? (picker ? 28 : 20) : 0;
    const bool bold = b.look != Look::Plain;
    const float size = link ? 14.f : h < 40 ? 14.f : 16.f;
    const int padding = link || check ? 0 : 12;
    const float space = std::max(1, w - prefix - suffix - 2 * padding);
    const float labelWidth = std::min(space, std::ceil(renderer.textWidth(b.label, size, bold)) + 2.f);
    const float start = link || check || picker ? x + padding : x + (w - labelWidth - prefix - suffix) / 2;
    if (b.icon != Icon::None) {
        auto color = primary || !enabled ? ink : b.icon == Icon::Bell || b.icon == Icon::Moon ?
                     colors.snooze : colors.accent;
        if (b.icon == Icon::Download && link) {
            s.ellipse(start, mid-10, 20, 20, colors.green);
            color = colors.well;
        }
        symbol(s, b.icon, start + 10, mid, color, link ? colors.top : fill);
    }
    s.text(start + prefix, mid, b.label, size, ink, bold, DWRITE_TEXT_ALIGNMENT_LEADING, labelWidth, 12);
    if (suffix) symbol(s, b.suffix, picker ? x+w-20 : start+prefix+labelWidth+11, mid,
                       primary ? ink : colors.muted, fill);
}
} // namespace kiki::gadget_app::vps_ui
