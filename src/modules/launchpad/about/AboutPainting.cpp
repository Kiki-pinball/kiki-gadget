#include "platform/windows/dialogs/DialogButton.h"
#include "platform/windows/DpiScaling.h"
#include "AboutPainting.h"

#include "ContributorCatalog.h"

#include <vector>

namespace kiki::native::about {

int scaledPixels(HWND window, int value) {
    const UINT dpi = window ? GetDpiForWindow(window) : 96;
    return kiki::native::dpi_scaling::pixels(static_cast<int>(dpi ? dpi : 96), value);
}

void drawActionButton(const DRAWITEMSTRUCT &draw, const DialogTheme &theme,
                      HFONT bodyFont, bool primary) {
    drawDialogButton(draw, theme, bodyFont, primary);
}

namespace {

struct AboutRow {
    std::wstring label;
    std::wstring value;
};

/* A panel is a heading band, then its rows, then a little air above the
 * frame's bottom edge; the panels stack with a gap, and the buttons sit under
 * the last one. Window height adds the caption and the bottom margin. */
constexpr int kPanelsTop = 106;
constexpr int kRowsTop = 44;
constexpr int kPanelBottomPad = 14;
constexpr int kPanelGap = 12;
constexpr int kComponentPitch = 24;
constexpr int kButtonsGap = 22;
constexpr int kButtonHeight = 40;
constexpr int kWindowBottom = 48;

}  // namespace

Geometry geometryFor(size_t componentRows) {
    Geometry geometry;
    geometry.componentsTop = kPanelsTop;
    geometry.componentsBottom = geometry.componentsTop + kRowsTop +
                                static_cast<int>(componentRows) * kComponentPitch +
                                kPanelBottomPad;
    geometry.repositoriesTop = geometry.componentsBottom + kPanelGap;
    geometry.repositoriesBottom = geometry.repositoriesTop + kRowsTop + repositoryRows() * 32 + kPanelBottomPad;
    geometry.buttonsTop = geometry.repositoriesBottom + kButtonsGap;
    geometry.windowHeight = geometry.buttonsTop + kButtonHeight + kWindowBottom;
    return geometry;
}

namespace {

RECT drawPanel(HWND window, HDC device, const DialogTheme &theme,
               const PaintFonts &fonts, int top, int bottom,
               const wchar_t *heading) {
    RECT client{};
    GetClientRect(window, &client);
    RECT panel{scaledPixels(window, 28), scaledPixels(window, top),
               client.right - scaledPixels(window, 28),
               scaledPixels(window, bottom)};
    HBRUSH panelBrush = CreateSolidBrush(theme.field);
    HPEN panelPen = CreatePen(PS_SOLID, 1, theme.secondaryEdge);
    const HGDIOBJ oldBrush = SelectObject(device, panelBrush);
    const HGDIOBJ oldPen = SelectObject(device, panelPen);
    RoundRect(device, panel.left, panel.top, panel.right, panel.bottom,
              scaledPixels(window, 18), scaledPixels(window, 18));
    SelectObject(device, oldPen);
    SelectObject(device, oldBrush);
    DeleteObject(panelPen);
    DeleteObject(panelBrush);
    RECT headingRect{panel.left + scaledPixels(window, 18),
                     panel.top + scaledPixels(window, 11),
                     panel.right - scaledPixels(window, 18),
                     panel.top + scaledPixels(window, 37)};
    SelectObject(device, fonts.title);
    SetTextColor(device, theme.text);
    DrawTextW(device, heading, -1, &headingRect,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    return panel;
}

void drawRows(HWND window, HDC device, const DialogTheme &theme,
              const PaintFonts &fonts, const RECT &panel,
              const std::vector<AboutRow> &rows, int pitch) {
    int y = panel.top + scaledPixels(window, kRowsTop);
    for (const AboutRow &row : rows) {
        RECT label{panel.left + scaledPixels(window, 18), y,
                   panel.left + scaledPixels(window, 178),
                   y + scaledPixels(window, pitch - 2)};
        RECT value{panel.left + scaledPixels(window, 178), y,
                   panel.right - scaledPixels(window, 18),
                   y + scaledPixels(window, pitch - 2)};
        SelectObject(device, fonts.body);
        SetTextColor(device, theme.text);
        DrawTextW(device, row.label.c_str(), -1, &label,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS |
                      DT_NOPREFIX);
        SelectObject(device, fonts.small);
        SetTextColor(device, theme.mutedText);
        DrawTextW(device, row.value.c_str(), -1, &value,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS |
                      DT_NOPREFIX);
        y += scaledPixels(window, pitch);
    }
}

}  // namespace

void paintDialog(HWND window, HDC device, const std::wstring &versionText,
                 const std::vector<ComponentRow> &components,
                 const Geometry &geometry, const DialogTheme &theme,
                 const PaintFonts &fonts) {
    RECT client{};
    GetClientRect(window, &client);
    HBRUSH background = CreateSolidBrush(theme.background);
    FillRect(device, &client, background);
    DeleteObject(background);
    SetBkMode(device, TRANSPARENT);
    RECT brand{scaledPixels(window, 30), scaledPixels(window, 24),
               client.right - scaledPixels(window, 30),
               scaledPixels(window, 66)};
    SelectObject(device, fonts.brand);
    SetTextColor(device, theme.text);
    ui_style::drawLabel(device, brand, GetDpiForWindow(window), L"Kiki Gadget",
                        theme.background, theme.text, ui_style::surface_style::title, true);
    RECT version = brand;
    version.top = scaledPixels(window, 67);
    version.bottom = scaledPixels(window, 93);
    SelectObject(device, fonts.body);
    SetTextColor(device, theme.primary);
    const std::wstring identity = L"v" + versionText + L"   /   Kiki Project contributors";
    ui_style::drawLabel(device, version, GetDpiForWindow(window), identity,
                        theme.background, theme.primary, ui_style::surface_style::secondary);
    const RECT installed =
        drawPanel(window, device, theme, fonts, geometry.componentsTop,
                  geometry.componentsBottom, installedTitle);
    std::vector<AboutRow> componentRows;
    for (const ComponentRow &row : components)
        componentRows.push_back({row.label, row.value});
    drawRows(window, device, theme, fonts, installed, componentRows,
             kComponentPitch);

    drawPanel(window, device, theme, fonts, geometry.repositoriesTop,
              geometry.repositoriesBottom, projectsTitle);
}

}  // namespace kiki::native::about
