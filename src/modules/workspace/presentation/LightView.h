#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include "modules/game_library/playfield/PlayfieldLayout.h"
#include "ExpressionLighting.h"
#include <string>
#include <vector>

namespace kiki::native::light_view {

int expressionHit(const RECT &canvas, const expression::Panel &panel, int x, int y);
void paintExpression(HDC device, const RECT &canvas, const expression::Panel &panel,
                     const expression::Frame &frame, int selected, double scale, int bloomPercent,
                     COLORREF text, COLORREF muted);

struct Lamp {
    std::wstring id;
    std::wstring name;
    std::wstring kind;
    double value = 0;
    bool active = false;
};

using Positions = std::map<std::wstring, game_library::playfield::Point>;
using Placements = game_library::playfield::Placements;
RECT fitImage(const RECT &available, Gdiplus::Image *image);
/* Draws the artwork and one marker per placed lamp at its position. With
 * `placements`, a lamp listed in several spots is drawn at every spot with
 * the same colour (a speaker pixel lights both speaker rings). */
void paint(HDC device, const RECT &canvas, Gdiplus::Image *image,
           const std::vector<Lamp> &lamps, const Positions &positions,
           const std::wstring &selected, double scale, int bloomPercent,
           const Placements *placements = nullptr);
std::wstring hitTest(const RECT &canvas, const std::vector<Lamp> &lamps,
                     const Positions &positions, int x, int y, double scale);

}  // namespace kiki::native::light_view
