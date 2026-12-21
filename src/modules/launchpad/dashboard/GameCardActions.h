#pragma once
#include <algorithm>
#include <array>
namespace kiki::native::game_card_actions {
inline constexpr int height = 40, pad = 16, gap = 12, editorHeight = 26;
inline constexpr int bandHeight = pad + height * 3 + gap * 4 + editorHeight + 28;
struct Rect { int x, y, width, height; };
struct Heading { int height; bool showDetails; bool showLabel; };
inline Heading heading(int cardHeight, bool hasNote) {
    const int detailHeight = 14 + 20 * (hasNote ? 4 : 3);
    const bool details = cardHeight >= bandHeight + detailHeight + 92;
    const int available = cardHeight - bandHeight - (details ? detailHeight + 12 : 0) - 24;
    const int height = std::clamp(available, 32, 104);
    return {height, details, height >= 64};
}
struct Layout {
    std::array<Rect, 2> media;
    std::array<Rect, 5> utilities;
    std::array<Rect, 2> launch;
    Rect editor, nextStep;
};
// Logical pixels; the app scales these rectangles once for the window DPI.
inline Layout layout(int left, int bottom, int width, bool showDrive = true, bool showManual = true) {
    Layout out{};
    const int content = std::max(1, width - 2 * pad);
    const int launchY = bottom - pad - height;
    const int mediaY = launchY - 24 - gap - height;
    const int editorY = mediaY - gap - editorHeight;
    const int utilityY = editorY - gap - height;
    const int mediaWidth = std::max(1, (content - gap) / 2);
    out.media[0] = {left + pad, mediaY, mediaWidth, height};
    out.media[1] = {left + pad + mediaWidth + gap, mediaY, std::max(1, content - gap - mediaWidth), height};

    const std::array<bool, 5> visible{showDrive, true, showManual, true, true};
    const int count = static_cast<int>(std::count(visible.begin(), visible.end(), true));
    const int available = std::max(count, content - gap * (count - 1));
    int column = 0;
    for (size_t i = 0; i < visible.size(); ++i) {
        if (!visible[i]) continue;
        const int start = column * available / count;
        const int end = (column + 1) * available / count;
        out.utilities[i] = {left + pad + start + column * gap, utilityY, end - start, height};
        ++column;
    }
    constexpr int romWidth = 82;
    out.launch[1] = {left + pad, launchY, content, height};
    out.launch[0] = {left + pad + content - romWidth, editorY, romWidth, editorHeight};
    out.editor = {left + pad, editorY, content - romWidth - gap, editorHeight};
    out.nextStep = {left + pad, launchY - 24, content, 20};
    return out;
}
} // namespace kiki::native::game_card_actions
