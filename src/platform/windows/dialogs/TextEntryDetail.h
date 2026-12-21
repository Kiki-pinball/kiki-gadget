#pragma once

#include "TextEntryDialog.h"
#include "TextEntryLayout.h"
#include "../style/ControlSurface.h"
#include "modules/workspace/shell/ToolWindowChrome.h"

namespace kiki::native::text_entry::detail {

constexpr int kEdit = 29101, kInstruction = 29102, kDetail = 29103, kLink = 29104;

struct Context {
    std::wstring instruction, initialValue;
    Options options;
    std::wstring result;
    bool accepted = false;
    Layout layout;
    HFONT titleFont = nullptr, bodyFont = nullptr;
    HBRUSH header = nullptr, field = nullptr;
    tool_theme::Theme theme = tool_theme::kDefaultTheme;
    ui_style::surface_style::Colors colors = ui_style::surface_style::colors(theme);

    Context() = default;
    Context(const Context &) = delete;
    Context &operator=(const Context &) = delete;
    ~Context() {
        if (header) DeleteObject(header);
        if (field) DeleteObject(field);
        if (titleFont) DeleteObject(titleFont);
        if (bodyFont) DeleteObject(bodyFont);
        if (options.sensitive) {
            SecureZeroMemory(initialValue.data(), initialValue.size()*sizeof(wchar_t));
            SecureZeroMemory(result.data(), result.size()*sizeof(wchar_t));
        }
    }

    HWND open(HWND owner, const std::wstring &title, const DialogTheme &fallback);
    std::wstring readEntry(HWND edit);

    void place(HWND control, UINT dpi) const {
        const auto at = [&]() -> RECT {
            switch (GetDlgCtrlID(control)) {
                case kInstruction: return layout.instruction;
                case kDetail: return layout.detail;
                case kEdit: return layout.edit;
                case kLink: return layout.link;
                case IDCANCEL: return layout.cancel;
                default: return layout.accept;
            }
        }();
        const int inset = options.multiline && GetDlgCtrlID(control) == kEdit
            ? dpi_scaling::pixels(dpi, ui_style::space::small) : 0;
        MoveWindow(control, at.left+inset, at.top+inset, at.right-at.left-2*inset,
                   at.bottom-at.top-2*inset, FALSE);
    }

    void paint(HWND window, HDC dc) const {
        // Keep the native static labels and actions on solid ends of the
        // same gradient. The edit still handles selection, IME and scrolling.
        const auto dpi = dpi_scaling::forWindow(window);
        const int gap = dpi_scaling::pixels(dpi, ui_style::space::large);
        const RECT top{0, 0, layout.width, layout.edit.top-gap};
        const RECT middle{0, top.bottom, layout.width, layout.edit.bottom+gap};
        const RECT bottom{0, middle.bottom, layout.width, layout.height};
        FillRect(dc, &top, header);
        const auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
        const auto previous = SetDCBrushColor(dc, colors.bottom);
        FillRect(dc, &bottom, brush);
        if (!ui_style::drawControl(dc, middle, dpi, colors.bottom, [&](auto &s, float w, float h) {
            s.background(w, h, colors);
            if (options.multiline) {
                const float scale = dpi / 96.f;
                const float x = layout.edit.left / scale, y = gap / scale;
                s.box(x+.5f, y+.5f, w-2*x-1, h-2*y-1, colors.well, ui_style::field::corner, colors.line);
            }
        })) {
            FillRect(dc, &middle, brush);
            if (options.multiline) FillRect(dc, &layout.edit, field);
        }
        SetDCBrushColor(dc, previous);
    }

    DialogTheme buttons() const {
        DialogTheme face;
        face.background = colors.bottom;
        face.primary = face.primaryEdge = colors.accent;
        face.primaryText = colors.well;
        face.secondary = colors.button;
        face.secondaryEdge = colors.line;
        face.text = colors.text;
        face.mutedText = colors.muted;
        face.primaryPressed = ui_style::surface_style::actionFill(face.primary, face.primaryText, true);
        face.secondaryPressed = ui_style::surface_style::actionFill(face.secondary, face.text, true);
        return face;
    }
};

} // namespace kiki::native::text_entry::detail
