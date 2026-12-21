#include "KikiGadgetOperations.h"
#include "platform/windows/style/SpecialtyColors.h"
#include "platform/windows/FittedText.h"

namespace kiki::gadget_app {
int tableIntegrationBadgeWidth(HDC device, HFONT font, UINT dpi,
    TableIntegration integration, kiki::native::table_script::RomRequirement requirement) {
    const int saved = SaveDC(device);
    if (font) SelectObject(device, font);
    const auto *label = kiki::native::table_script::integrationLabel(integration, requirement);
    SIZE size{};
    GetTextExtentPoint32W(device, label, static_cast<int>(wcslen(label)), &size);
    RestoreDC(device, saved);
    return size.cx + dpiPixels(dpi, 8);
}

void drawTableIntegrationBadge(HDC device, const RECT &bounds, UINT dpi,
    HFONT font, TableIntegration integration, kiki::native::table_script::RomRequirement requirement) {
    namespace style = kiki::native::ui_style;
    const int saved = SaveDC(device);
    const COLORREF color = integration == TableIntegration::Kiki ? style::badge::kikiTable
        : integration != TableIntegration::Unknown ? style::badge::vpxTable : style::badge::unknownTable;
    HBRUSH brush = CreateSolidBrush(color);
    SelectObject(device, brush);
    SelectObject(device, GetStockObject(NULL_PEN));
    RoundRect(device, bounds.left, bounds.top, bounds.right, bounds.bottom,
              dpiPixels(dpi, 8), dpiPixels(dpi, 8));
    if (font) SelectObject(device, font);
    SetBkMode(device, TRANSPARENT);
    SetTextColor(device, style::color::text);
    RECT text = bounds;
    InflateRect(&text, -dpiPixels(dpi, 4), 0);
    if (text.right > text.left) {
        const auto *label = kiki::native::table_script::integrationLabel(integration, requirement);
        SIZE size{};
        GetTextExtentPoint32W(device, label, static_cast<int>(wcslen(label)), &size);
        if (size.cx <= text.right - text.left && size.cy <= text.bottom - text.top)
            DrawTextW(device, label, -1, &text, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        else
            kiki::native::drawFittedText(device, reinterpret_cast<HFONT>(GetCurrentObject(device, OBJ_FONT)), label, text, true);
    }
    RestoreDC(device, saved);
    DeleteObject(brush);
}
} // namespace kiki::gadget_app
