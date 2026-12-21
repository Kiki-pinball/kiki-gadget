#pragma once

#include "AboutComponents.h"

#include "platform/windows/dialogs/DialogTheme.h"

#include <windows.h>

#include <string>
#include <vector>

namespace kiki::native::about {

struct PaintFonts {
    HFONT brand = nullptr;
    HFONT title = nullptr;
    HFONT body = nullptr;
    HFONT small = nullptr;
};

int scaledPixels(HWND window, int value);

/* The page's vertical layout in 96-dpi units, sized from the rows each panel
 * shows so a rounded frame always encloses its own lines. */
struct Geometry {
    int componentsTop = 0;
    int componentsBottom = 0;
    int repositoriesTop = 0;
    int repositoriesBottom = 0;
    int buttonsTop = 0;
    int windowHeight = 0;
};

Geometry geometryFor(size_t componentRows);

void paintDialog(HWND window, HDC device, const std::wstring &version,
                 const std::vector<ComponentRow> &components,
                 const Geometry &geometry, const DialogTheme &theme,
                 const PaintFonts &fonts);

/* Close is the primary action; Copy is the secondary one. */
void drawActionButton(const DRAWITEMSTRUCT &draw, const DialogTheme &theme,
                      HFONT bodyFont, bool primary);

}  // namespace kiki::native::about
