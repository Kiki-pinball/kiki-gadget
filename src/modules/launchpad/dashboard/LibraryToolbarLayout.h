#pragma once

#include "HeaderLayout.h"

namespace kiki::launchpad::dashboard::library_toolbar {
struct Layout {
    int actionsLeft, actionsTop;
    int informationLeft, informationTop, informationRight;
    int galleryTop;
};

inline Layout layout(int width, bool showInformation) {
    const int offset = header::layout(width).contentOffset;
    const int actionsTop = 86 + offset;
    const int actionsLeft = width - 36 - 56 - 206 - 12 - 44 - 18 - 120;
    const bool sharedRow = width >= 1050;
    const int informationTop = (sharedRow ? 86 : 136) + offset;
    return {actionsLeft, actionsTop, 36, informationTop,
        sharedRow ? actionsLeft - 18 : width - 36,
        showInformation ? informationTop + 114 : actionsTop + 52};
}
} // namespace kiki::launchpad::dashboard::library_toolbar
