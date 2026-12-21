#pragma once

#include <algorithm>

namespace kiki::native::choice::detail {

// A list longer than this gets a search box. Shorter lists are read faster
// than they are typed into, so they show only their rows.
inline constexpr int kSearchableListSize = 8;
// Space between the description and a list that has no search box.
inline constexpr int kListGap = 8;

constexpr bool searchable(int count) { return count > kSearchableListSize; }

// Logical pixels throughout; the entire dialog, not just its description,
// must fit the monitor work area at the current DPI. Everything above
// contentTop is the header band that drags the window.
struct Geometry {
    int width = 640, height = 322, contentTop = 59, contentHeight = 45;
    int choicesTop = 116, choicesHeight = 152, footerTop = 270;
    bool list = false, compact = false, search = false;
    int rowHeight = 64, buttonPitch = 76, searchHeight = 0;
};

inline Geometry calculateGeometry(int workWidth, int workHeight, int count,
                                  int measuredContent, bool verification, bool review = false) {
    Geometry result;
    result.width = std::max(1, std::min(review ? 704 : 640, workWidth - 24));
    const int maximum = std::max(1, workHeight - 24);
    if (review && count <= 4) {
        // Keep actions visible at high DPI. Only the file summary needs to scroll.
        const int footer = 54 + (verification ? 40 : 0);
        const bool dense = count >= 3 && maximum < 88 + 16 + count * 76 + footer + 84;
        const int top = dense ? 76 : 88;
        const int pitch = dense ? 62 : 76;
        const int fixed = top + 16 + count * pitch + footer;
        const int minimum = dense ? 56 : 84;
        if (maximum >= fixed + minimum) {
            result.rowHeight = dense ? 54 : 64;
            result.buttonPitch = pitch;
            result.contentTop = top;
            result.contentHeight = std::clamp(measuredContent + 8, dense ? 56 : 64, std::min(284, maximum - fixed));
            result.choicesTop = result.contentTop + result.contentHeight + 16;
            result.choicesHeight = count * pitch;
            result.height = fixed + result.contentHeight;
            result.footerTop = result.height - 54;
            return result;
        }
    }
    result.contentHeight = std::clamp(measuredContent, 32, 200);
    const int natural = 71 + result.contentHeight + count * 76 + 54 + (verification ? 40 : 0);
    result.list = count > 4 || natural > maximum;
    if (!result.list) {
        result.height = natural;
        result.choicesTop = 71 + result.contentHeight;
        result.choicesHeight = count * 76;
    } else {
        result.height = std::min(maximum, 680);
        result.compact = result.height < 340;
        result.rowHeight = result.compact ? 48 : 64;
        result.search = searchable(count);
        result.searchHeight = !result.search ? 0 : result.compact ? 34 : 44;
        result.contentTop = result.compact ? 40 : 59;
        const int header = result.compact ? 40 : 71;
        const int footer = (result.compact ? 44 : 54) + (verification ? 40 : 0);
        const int band = result.search ? result.searchHeight : kListGap;
        result.contentHeight = std::max(0, std::min(result.contentHeight,
            result.height - header - band - result.rowHeight - 8 - footer));
        result.choicesTop = header + result.contentHeight + band;
        result.choicesHeight = std::max(1, result.height - result.choicesTop - footer - 8);
    }
    result.footerTop = result.height - (result.compact ? 44 : 54);
    return result;
}

} // namespace kiki::native::choice::detail
