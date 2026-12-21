#pragma once

#include <windows.h>
#include <algorithm>
#include <cstdlib>
#include <string>

namespace kiki::native {

// The caller owns the returned font. Measure with the same wrapping flags
// used to paint, including the width of words that cannot wrap.
inline HFONT fittedTextFont(HDC device, HFONT base, const std::wstring &text,
                           const RECT &bounds) {
    LOGFONTW font{};
    if (!GetObjectW(base, sizeof(font), &font)) return nullptr;
    int low = 1;
    int high = std::max(1L, std::abs(font.lfHeight));
    int best = 1;
    while (low <= high) {
        const int size = (low + high) / 2;
        font.lfHeight = -size;
        HFONT candidate = CreateFontIndirectW(&font);
        if (!candidate) return nullptr;
        HGDIOBJ previous = SelectObject(device, candidate);
        RECT measured{0, 0, bounds.right - bounds.left, 0};
        DrawTextW(device, text.c_str(), static_cast<int>(text.size()), &measured,
                  DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(device, previous);
        DeleteObject(candidate);
        if (measured.right <= bounds.right - bounds.left &&
            measured.bottom <= bounds.bottom - bounds.top) {
            best = size;
            low = size + 1;
        } else {
            high = size - 1;
        }
    }
    font.lfHeight = -best;
    return CreateFontIndirectW(&font);
}

inline void drawFittedText(HDC device, HFONT base, const std::wstring &text,
                           RECT bounds, bool centered) {
    HFONT font = fittedTextFont(device, base, text, bounds);
    HGDIOBJ previous = SelectObject(device, font ? font : base);
    if (centered) {
        RECT measured{0, 0, bounds.right - bounds.left, 0};
        DrawTextW(device, text.c_str(), static_cast<int>(text.size()), &measured,
                  DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        bounds.top += std::max(0L, (bounds.bottom - bounds.top - measured.bottom) / 2);
    }
    DrawTextW(device, text.c_str(), static_cast<int>(text.size()), &bounds,
              (centered ? DT_CENTER : DT_LEFT) | DT_WORDBREAK | DT_NOPREFIX);
    SelectObject(device, previous);
    if (font) DeleteObject(font);
}

}  // namespace kiki::native
