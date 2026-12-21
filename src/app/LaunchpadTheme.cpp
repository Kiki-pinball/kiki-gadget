#include "KikiGadgetOperations.h"
#include "platform/windows/OwnerDrawButton.h"
#include "platform/windows/style/SpecialtyColors.h"
#include "platform/windows/style/SemanticColors.h"
#include "platform/windows/style/Style.h"
#include "modules/workspace/shell/ToolWindowChrome.h"

namespace ui_style = kiki::native::ui_style;

namespace kiki::gadget_app {

HWND addControl(HWND window, HFONT font, DWORD extended, const wchar_t *kind,
                const wchar_t *text, DWORD style, int id) {
    // WS_CLIPSIBLINGS keeps overlapping controls (the Run/Configure buttons
    // over the selected-game panel) from painting over each other.
    HWND control = CreateWindowExW(
        extended, kind, text, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | style,
        0, 0, 10, 10, window,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
    if (_wcsicmp(kind, L"BUTTON") == 0)
        native::owner_draw_button::apply(control);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    SetWindowTheme(control, L"DarkMode_Explorer", nullptr);
    kiki::native::text_input_style::apply(control);
    if (_wcsicmp(kind, L"COMBOBOX") == 0)
        kiki::native::text_input_style::applyToEditableComboBox(control);
    return control;
}

bool highContrastEnabled() {
    HIGHCONTRASTW contrast{};
    contrast.cbSize = sizeof(contrast);
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast),
                                 &contrast, 0) &&
           (contrast.dwFlags & HCF_HIGHCONTRASTON);
}

int dpiPixels(UINT dpi, int logicalPixels) {
    return kiki::native::dpi_scaling::pixels(dpi, logicalPixels);
}

int dpiLogical(UINT dpi, int physicalPixels) {
    return kiki::native::dpi_scaling::logical(dpi, physicalPixels);
}

void createFonts(AppState *state) {
    HFONT previousFont = state->font;
    HFONT previousTitle = state->titleFont;
    HFONT previousCardTitle = state->cardTitleFont;
    HFONT previousSmall = state->smallFont;
    const auto height = [&](int points) {
        return kiki::native::dpi_scaling::fontHeight(state->dpi, points);
    };
    state->font = ui_style::createPixelFont(height(ui_style::font::bodyPoints), FW_NORMAL, ui_style::font::bodyFace);
    state->titleFont = ui_style::createPixelFont(height(ui_style::font::titlePoints), FW_SEMIBOLD, ui_style::font::displayFace);
    state->cardTitleFont = ui_style::createPixelFont(height(ui_style::font::heroPoints), FW_SEMIBOLD, ui_style::font::displayFace);
    state->smallFont = ui_style::createPixelFont(height(ui_style::font::detailPoints), FW_NORMAL, ui_style::font::bodyFace);
    if (state->window) {
        EnumChildWindows(
            state->window,
            [](HWND child, LPARAM parameter) -> BOOL {
                auto *owner = reinterpret_cast<AppState *>(parameter);
                // Each embedded view owns its fonts and handles its own DPI change.
                if (GetParent(child) != owner->window) return TRUE;
                wchar_t kind[32]{};
                GetClassNameW(child, kind, static_cast<int>(std::size(kind)));
                const HFONT font = (_wcsicmp(kind, L"STATIC") == 0 ||
                                    GetDlgCtrlID(child) == IdSimpleEditorLaunch)
                                       ? owner->smallFont : owner->font;
                SendMessageW(child, WM_SETFONT,
                             reinterpret_cast<WPARAM>(font), TRUE);
                return TRUE;
            },
            reinterpret_cast<LPARAM>(state));
    }
    if (previousFont) DeleteObject(previousFont);
    if (previousTitle) DeleteObject(previousTitle);
    if (previousCardTitle) DeleteObject(previousCardTitle);
    if (previousSmall) DeleteObject(previousSmall);
}

void createThemeBrushes(AppState *state) {
    if (state->backgroundBrush) DeleteObject(state->backgroundBrush);
    if (state->panelBrush) DeleteObject(state->panelBrush);
    if (state->editBrush) DeleteObject(state->editBrush);
    if (state->simpleBrush) DeleteObject(state->simpleBrush);
    const bool highContrast = highContrastEnabled();
    state->backgroundBrush = CreateSolidBrush(
        highContrast ? GetSysColor(COLOR_WINDOW) : ui_style::color::background);
    state->panelBrush = CreateSolidBrush(
        highContrast ? GetSysColor(COLOR_WINDOW) : ui_style::color::panel);
    state->editBrush = CreateSolidBrush(
        highContrast ? GetSysColor(COLOR_WINDOW) : ui_style::color::field);
    state->simpleBrush = CreateSolidBrush(
        highContrast ? GetSysColor(COLOR_WINDOW) : ui_style::color::launchpadBackground);
}

LaunchpadPalette launchpadPalette(const AppState *state) {
    return kiki::native::tool_theme::launchpadForPalette(
        state ? state->workbench.launchpadPalette : L"purple");
}

COLORREF colorRef(UINT32 color) {
    return kiki::native::tool_theme::colorRef(color);
}

COLORREF blendColor(COLORREF start, COLORREF end, int numerator,
                    int denominator) {
    return kiki::native::tool_theme::blendColor(start, end, numerator,
                                                denominator);
}

kiki::native::DialogTheme dialogTheme(const AppState *state) {
    return kiki::native::tool_theme::dialogForPalette(
        state ? state->workbench.launchpadPalette : L"purple");
}

void redrawWindowAndChildren(HWND window) {
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void applyWindowChrome(AppState *state) {
    if (!state || !state->window) return;
    const DWORD windowState = static_cast<DWORD>(
        GetWindowLongPtrW(state->window, GWL_STYLE)) &
        (WS_VISIBLE | WS_MINIMIZE | WS_MAXIMIZE | WS_DISABLED);
    SetWindowLongPtrW(state->window, GWL_STYLE,
                      kMainWindowStyle | windowState);
    /* Reassert the stable native title after every palette-driven frame
     * rebuild. The custom header is presentation; this text is OS identity. */
    const std::wstring productTitle =
        std::wstring(kProductName) + L" " + versionText();
    native::custom_window_chrome::setNativeTitle(state->window,
                                                  productTitle.c_str());
    kiki::native::tool_chrome::applyFrame(
        state->window,
        kiki::native::tool_theme::forPalette(
            state->workbench.launchpadPalette));
    SetWindowPos(state->window, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                     SWP_FRAMECHANGED);
}

}  // namespace kiki::gadget_app
