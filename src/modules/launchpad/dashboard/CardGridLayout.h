#pragma once

namespace kiki::launchpad::dashboard {

struct SquareCardGrid {
    int columns = 1;
    int rows = 0;
    int cardSize = 0;
    int gap = 0;
    int left = 0;
    int top = 0;
};

struct CardRectangle {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
};

SquareCardGrid calculateLargestSquareCardGridThatFits(
    int availableWidth, int availableHeight, int cardCount,
    int preferredGap);
// A fixed preferred size reflows by width and may scroll vertically.
SquareCardGrid calculatePreferredSquareCardGrid(int width, int height, int count,
                                                int gap, int preferredSize);
int squareCardGridHeight(const SquareCardGrid &grid);
CardRectangle squareCardRectangle(const SquareCardGrid &grid, int index);

}  // namespace kiki::launchpad::dashboard
