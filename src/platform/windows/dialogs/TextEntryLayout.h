#pragma once

#include "../DpiScaling.h"
#include "../style/SurfaceStyle.h"
#include <algorithm>
#include <string>

namespace kiki::native::text_entry::detail {

// Physical pixels measured with the same fonts and wrapping as the controls.
struct Layout {
    RECT instruction{}, detail{}, edit{}, cancel{}, accept{}, link{};
    int width = 0, height = 0;
};

inline Layout measureLayout(HDC dc, UINT dpi, int width, HFONT titleFont,
                            HFONT bodyFont, const std::wstring &instruction,
                            const std::wstring &detail, const std::wstring &acceptLabel,
                            const std::wstring &linkLabel = {}, int editHeight = 34) {
    const auto px = [dpi](int value) { return dpi_scaling::pixels(dpi, value); };
    const int margin = px(28), content = std::max(1, width - 2 * margin);
    const auto textHeight = [&](HFONT font, const std::wstring &text) {
        RECT measured{0, 0, content, 0};
        const auto old = SelectObject(dc, font);
        DrawTextW(dc, text.c_str(), -1, &measured, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, old);
        return static_cast<int>(measured.bottom);
    };
    Layout layout;
    layout.width = width;
    int y = px(25);
    layout.instruction = {margin, y, margin + content, y + textHeight(titleFont, instruction)};
    y = layout.instruction.bottom;
    if (!detail.empty()) {
        y += px(8);
        layout.detail = {margin, y, margin + content, y + textHeight(bodyFont, detail)};
        y = layout.detail.bottom;
    }
    y += px(24);
    layout.edit = {margin, y, margin + content, y + px(editHeight)};
    y = layout.edit.bottom + px(20);
    const int gap = px(12);
    const auto old = SelectObject(dc, bodyFont);
    SIZE label{};
    GetTextExtentPoint32W(dc, acceptLabel.c_str(), static_cast<int>(acceptLabel.size()), &label);
    SelectObject(dc, old);
    const int button = std::min((content - gap) / 2, std::max(px(130), static_cast<int>(label.cx) + px(32)));
    const int action = px(ui_style::surface_style::actionHeight);
    layout.accept = {width - margin - button, y, width - margin, y + action};
    layout.cancel = {layout.accept.left - gap - button, y, layout.accept.left - gap, y + action};
    if(!linkLabel.empty()) {
        const auto previous=SelectObject(dc,bodyFont);
        SIZE linkText{};
        GetTextExtentPoint32W(dc,linkLabel.c_str(),static_cast<int>(linkLabel.size()),&linkText);
        SelectObject(dc,previous);
        const int linkWidth=std::min(content,static_cast<int>(linkText.cx)+px(12));
        layout.link={margin,y,margin+linkWidth,y+action};
        if(layout.link.right+gap>layout.cancel.left) {
            OffsetRect(&layout.cancel,0,action+px(ui_style::space::medium));
            OffsetRect(&layout.accept,0,action+px(ui_style::space::medium));
        }
    }
    layout.height = layout.accept.bottom + px(25);
    return layout;
}

} // namespace kiki::native::text_entry::detail
