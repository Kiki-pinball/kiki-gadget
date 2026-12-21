#pragma once

#include <algorithm>

namespace kiki::native::toolkit_layout {

inline constexpr int kColumns = 3;
inline constexpr int kHeader = 42;

struct Metrics {
    int width, height, margin, top, footer;
};

constexpr Metrics metrics(bool collapsed) {
    return collapsed ? Metrics{194, 246, 9, 50, 57} : Metrics{420, 360, 12, 89, 70};
}

struct Cell { int x, y, width, height; };

// Split the full span so rounding leaves a single divider between neighbors.
constexpr Cell cell(Metrics m, int width, int height, int count, int index) {
    const int rows = std::max(1, (count + kColumns - 1) / kColumns);
    const int col = index % kColumns, row = index / kColumns;
    const int span = width - 2 * m.margin - 1;
    const int depth = height - m.top - m.footer - 1;
    const int left = span * col / kColumns, top = depth * row / rows;
    return {m.margin + 1 + left, m.top + 1 + top,
            std::max(1, span * (col + 1) / kColumns - left - 1),
            std::max(1, depth * (row + 1) / rows - top - 1)};
}

}  // namespace kiki::native::toolkit_layout
