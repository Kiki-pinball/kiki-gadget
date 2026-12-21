#pragma once

#include "Widgets.h"

namespace kiki::lite::ui {
// All glyphs use a 20 by 20 drawing area.
void glyph(int x, int y, Symbol kind, Fl_Color color);
void drawTile(int x, int y, Symbol kind, Fl_Color color);
} // namespace kiki::lite::ui
