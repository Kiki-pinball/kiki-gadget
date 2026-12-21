#include "KikiGadgetOperations.h"
#include "platform/windows/style/SpecialtyColors.h"
#include "platform/windows/style/SemanticColors.h"
namespace ui_style = kiki::native::ui_style;

namespace kiki::gadget_app {
void drawRomReadinessIcon(HDC device, const RECT &bounds, bool ready) {
    const COLORREF color = ready ? ui_style::color::success : ui_style::color::danger;
    const COLORREF background = ready ? ui_style::color::successFill : ui_style::color::dangerFill;
    HBRUSH backgroundBrush = CreateSolidBrush(background);
    HPEN edge = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ previousBrush = SelectObject(device, backgroundBrush);
    HGDIOBJ previousPen = SelectObject(device, edge);
    Ellipse(device, bounds.left, bounds.top, bounds.right, bounds.bottom);
    SelectObject(device, GetStockObject(HOLLOW_BRUSH));
    const int inset = std::max(3L, (bounds.right - bounds.left) / 5);
    Ellipse(device, bounds.left + inset, bounds.top + inset,
            bounds.right - inset, bounds.bottom - inset);
    const int center = std::max(2L, (bounds.right - bounds.left) / 10);
    const int centerX = (bounds.left + bounds.right) / 2;
    const int centerY = (bounds.top + bounds.bottom) / 2;
    SelectObject(device, backgroundBrush);
    Ellipse(device, centerX - center, centerY - center,
            centerX + center, centerY + center);
    SelectObject(device, previousPen);
    SelectObject(device, previousBrush);
    DeleteObject(edge);
    DeleteObject(backgroundBrush);
}

void drawVpxReadinessIcon(HDC device, const RECT &bounds, bool ready) {
    const COLORREF color = ready ? ui_style::color::success : ui_style::color::danger;
    const COLORREF background = ready ? ui_style::color::successFill : ui_style::color::dangerFill;
    HBRUSH backgroundBrush = CreateSolidBrush(background);
    HPEN edge = CreatePen(PS_SOLID, 1, color);
    HGDIOBJ previousBrush = SelectObject(device, backgroundBrush);
    HGDIOBJ previousPen = SelectObject(device, edge);
    RoundRect(device, bounds.left, bounds.top, bounds.right, bounds.bottom,
              8, 8);
    SelectObject(device, GetStockObject(HOLLOW_BRUSH));
    const int width = bounds.right - bounds.left;
    const int height = bounds.bottom - bounds.top;
    POINT cabinet[] = {
        {bounds.left + width * 3 / 10, bounds.top + height / 5},
        {bounds.right - width * 3 / 10, bounds.top + height / 5},
        {bounds.right - width / 5, bounds.bottom - height / 5},
        {bounds.left + width / 5, bounds.bottom - height / 5}};
    Polygon(device, cabinet, static_cast<int>(std::size(cabinet)));
    const int bumper = std::max(2, width / 12);
    const int centerX = (bounds.left + bounds.right) / 2;
    const int centerY = (bounds.top + bounds.bottom) / 2;
    Ellipse(device, centerX - bumper, centerY - bumper,
            centerX + bumper, centerY + bumper);
    MoveToEx(device, cabinet[3].x, cabinet[3].y, nullptr);
    LineTo(device, cabinet[3].x - width / 12, bounds.bottom - 2);
    MoveToEx(device, cabinet[2].x, cabinet[2].y, nullptr);
    LineTo(device, cabinet[2].x + width / 12, bounds.bottom - 2);
    SelectObject(device, previousPen);
    SelectObject(device, previousBrush);
    DeleteObject(edge);
    DeleteObject(backgroundBrush);
}

void drawTableTitleBackground(HDC device, const RECT &bounds, int radius) {
    HBRUSH background = CreateSolidBrush(ui_style::card::statusBackground);
    HPEN edge = CreatePen(PS_SOLID, 1, ui_style::card::statusEdge);
    HGDIOBJ previousBrush = SelectObject(device, background);
    HGDIOBJ previousPen = SelectObject(device, edge);
    RoundRect(device, bounds.left, bounds.top, bounds.right, bounds.bottom,
              radius, radius);
    SelectObject(device, previousPen);
    SelectObject(device, previousBrush);
    DeleteObject(edge);
    DeleteObject(background);
}
}  // namespace kiki::gadget_app
