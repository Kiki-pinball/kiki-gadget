#include "CardGridLayout.h"

#include <algorithm>
#include <limits>

namespace kiki::launchpad::dashboard {
namespace {

int gapThatStillLeavesRoomForCards(int available, int count,
                                   int preferredGap) {
    if (count <= 1) return std::max(0, preferredGap);
    return std::clamp(preferredGap, 0,
                      std::max(0, (available - count) / (count - 1)));
}

}  // namespace

SquareCardGrid calculateLargestSquareCardGridThatFits(
    int availableWidth, int availableHeight, int cardCount,
    int preferredGap) {
    SquareCardGrid best;
    if (availableWidth <= 0 || availableHeight <= 0 || cardCount <= 0)
        return best;

    const int outerPadding = std::clamp(
        preferredGap, 0,
        std::max(0, std::min(availableWidth, availableHeight) / 4));
    const int contentWidth = std::max(1, availableWidth - outerPadding * 2);
    const int contentHeight = std::max(1, availableHeight - outerPadding * 2);

    int fewestUnusedCells = std::numeric_limits<int>::max();
    for (int columns = 1; columns <= cardCount; ++columns) {
        const int rows = (cardCount + columns - 1) / columns;
        const int horizontalGap = gapThatStillLeavesRoomForCards(
            contentWidth, columns, preferredGap);
        const int verticalGap = gapThatStillLeavesRoomForCards(
            contentHeight, rows, preferredGap);
        const int gap = std::min(horizontalGap, verticalGap);
        const int cardWidth =
            (contentWidth - gap * (columns - 1)) / columns;
        const int cardHeight =
            (contentHeight - gap * (rows - 1)) / rows;
        const int cardSize = std::max(1, std::min(cardWidth, cardHeight));
        const int unusedCells = columns * rows - cardCount;
        if (cardSize < best.cardSize ||
            (cardSize == best.cardSize && unusedCells >= fewestUnusedCells))
            continue;
        best.columns = columns;
        best.rows = rows;
        best.cardSize = cardSize;
        best.gap = gap;
        fewestUnusedCells = unusedCells;
    }

    const int gridWidth = best.columns * best.cardSize +
                          (best.columns - 1) * best.gap;
    const int gridHeight = best.rows * best.cardSize +
                           (best.rows - 1) * best.gap;
    best.left = outerPadding + std::max(0, (contentWidth - gridWidth) / 2);
    best.top = outerPadding + std::max(0, (contentHeight - gridHeight) / 2);
    return best;
}

SquareCardGrid calculatePreferredSquareCardGrid(int width, int height, int count,
                                                int gap, int preferredSize) {
    if (preferredSize <= 0) return calculateLargestSquareCardGridThatFits(width, height, count, gap);
    SquareCardGrid grid;
    if (width <= 0 || height <= 0 || count <= 0) return grid;
    grid.gap = std::clamp(gap, 0, std::min(width, height) / 4);
    const int available = std::max(1, width - 2 * grid.gap);
    grid.cardSize = std::clamp(preferredSize, 1, available);
    grid.columns = std::min(count, std::max(1, (available + grid.gap) / (grid.cardSize + grid.gap)));
    grid.rows = (count + grid.columns - 1) / grid.columns;
    const int contentWidth = grid.columns * grid.cardSize + (grid.columns - 1) * grid.gap;
    grid.left = (width - contentWidth) / 2;
    grid.top = grid.gap;
    return grid;
}

int squareCardGridHeight(const SquareCardGrid &grid) {
    return grid.rows ? grid.top + grid.rows * (grid.cardSize + grid.gap) : 0;
}

CardRectangle squareCardRectangle(const SquareCardGrid &grid, int index) {
    if (grid.cardSize <= 0 || grid.rows <= 0 || index < 0)
        return {};
    const int column = index % grid.columns;
    const int row = index / grid.columns;
    const int left = grid.left + column * (grid.cardSize + grid.gap);
    const int top = grid.top + row * (grid.cardSize + grid.gap);
    return {left, top, left + grid.cardSize, top + grid.cardSize};
}

}  // namespace kiki::launchpad::dashboard
