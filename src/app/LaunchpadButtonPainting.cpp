#include "LaunchpadStyle.h"
#include "platform/windows/style/ControlSurface.h"
#include "modules/configuration/setup/SetupLocations.h"
#include "platform/windows/style/Surface.h"
#include "platform/windows/OwnerDrawButton.h"
#include "modules/updates/availability/UpdateBadge.h"
#include "platform/windows/style/SetupSurface.h"
#include "modules/launchpad/dashboard/GuidedSetupAura.h"
#include "modules/launchpad/dashboard/VpxNextStep.h"
#include "vpx/VpxRuntimeChoice.h"
#include "platform/windows/style/SpecialtyColors.h"
#include "platform/windows/style/Style.h"
#include "platform/windows/style/SemanticColors.h"

namespace ui_style = kiki::native::ui_style;

namespace kiki::gadget_app {

namespace {
namespace metrics = ui_style::surface_style::launchpad;
using Surface = ui_style::Surface2D;

void drawNavigation(Surface &face, UINT id, const wchar_t *caption, float w, float h,
                    const ui_style::surface_style::Colors &colors, bool tab,
                    bool selected, bool hovered, bool pressed, bool disabled) {
    const float x = w/2, y = h/2;
    const bool palette = id == IdSimplePaletteToggle;
    const auto ink = disabled ? ui_style::action::disabledText
        : (hovered || pressed || selected || palette) ? colors.text : colors.muted;
    const auto fill = pressed ? colors.group : hovered ? colors.selected : colors.top;
    face.clear(colors.top);
    if (tab) {
        if (hovered || pressed) face.box(2, 6, w-4, h-12, fill, metrics::compactCorner);
        face.text(x, y, caption, metrics::navigation, ink, false, DWRITE_TEXT_ALIGNMENT_CENTER, w-8);
        if (selected)
            face.line(metrics::tabInset, h-3, w-metrics::tabInset, h-3, colors.accent, 2.5f);
        return;
    }
    if (palette) {
        face.box(.5f, .5f, w-1, h-1, hovered || pressed ? colors.group : colors.button,
                 ui_style::surface_style::actionCorner, colors.line);
        face.ellipse(12, y-5, 10, 10, colors.accent);
        face.text(30, y, caption, metrics::utility, ink, false, DWRITE_TEXT_ALIGNMENT_LEADING, w-56, 12);
        face.line(w-20, y-2, w-16, y+2, colors.muted);
        face.line(w-16, y+2, w-12, y-2, colors.muted);
        return;
    }
    const bool close = id == IdSimpleWindowClose;
    if (hovered || pressed)
        face.box(1, 1, w-2, h-2, close ? ui_style::color::dangerFill : fill, metrics::compactCorner);
    if (close || id == IdSimpleWindowMinimize || id == IdSimpleWindowMaximize) {
        using Glyph = ui_style::WindowGlyph;
        const auto glyph = close ? Glyph::Close : id == IdSimpleWindowMinimize ? Glyph::Minimize
            : *caption == L'\u2750' ? Glyph::Restore : Glyph::Maximize;
        ui_style::drawWindowGlyph(face, glyph, x, y, ink, fill);
    } else {
        face.text(x,y,caption,id == IdSimpleDisplayScaling ? 16 : 20,ink,false,DWRITE_TEXT_ALIGNMENT_CENTER);
    }
}
}  // namespace

void drawButton(const DRAWITEMSTRUCT *item) {
    if (item->CtlID == kMaintainGameUpdates) {
        auto *owner = reinterpret_cast<AppState *>(GetWindowLongPtrW(GetParent(item->hwndItem), GWLP_USERDATA));
        paintGameUpdateButton(owner, item);
        return;
    }
    const bool selected = GetWindowLongPtrW(item->hwndItem, GWLP_USERDATA) != 0;
    const bool pressed = (item->itemState & ODS_SELECTED) != 0;
    const bool disabled = (item->itemState & ODS_DISABLED) != 0;
    const bool hovered = !disabled && GetPropW(item->hwndItem, kButtonHover);
    const bool tab = item->CtlID == IdSimpleGamesTab ||
                     item->CtlID == IdSimpleIcTab;
    const bool logIn = item->CtlID == IdSimpleLogIn;
    auto *state = reinterpret_cast<AppState *>(
        GetWindowLongPtrW(GetParent(item->hwndItem), GWLP_USERDATA));
    const auto colors = launchpadColors(state);
    const LaunchpadPalette palette = launchpadPalette(state);
    const bool simpleTopbar = item->CtlID == IdSimpleDisplayScaling || item->CtlID == IdSimpleDisplayOrientation || item->CtlID == IdSimpleUpdate ||
        item->CtlID == IdSimplePaletteToggle ||
        item->CtlID == IdSimpleWindowMinimize ||
        item->CtlID == IdSimpleWindowMaximize ||
        item->CtlID == IdSimpleWindowClose || tab;
    const bool guidedSetup = item->CtlID == IdSimpleGuidedSetup;
    const bool guidedReady = guidedSetup && selected;
    const bool gameAction = item->CtlID == IdSimplePlay || item->CtlID == IdSimpleRunRom;
    /* The launch-mode checkbox above the primary actions: green while the
     * editor launch is on, quiet secondary styling while tables launch
     * straight into play. */
    const bool editorToggle = item->CtlID == IdSimpleEditorLaunch;
    const bool editorChecked =
        editorToggle && state && state->workbench.vpxEditorLaunch;
    const auto *game = gameAction && state ? selectedSimpleTable(state) : nullptr;
    const bool mutedGameAction = gameAction && !game;
    const int gameIndex = game ? selectedSimpleTableIndex(state) : -1;
    const auto readiness = gameIndex >= 0 &&
        static_cast<size_t>(gameIndex) < state->gameReadiness.size()
            ? state->gameReadiness[gameIndex]
            : kiki::native::game_readiness::State{};
    const bool actionReady = item->CtlID == IdSimpleRunRom
        ? (game && game->integration != TableIntegration::Kiki ? readiness.vpx : readiness.rom) : readiness.vpx;
    const bool editorBypass = item->CtlID == IdSimplePlay && state &&
        kiki::native::game_readiness::editorBypassAvailable(
            state->workbench.vpxEditorLaunch,
            game && kiki::native::regularFile(selectedTableFile(state, *game)),
            readiness.vpx);
    // Yellow distinguishes the editor-only escape hatch from a fully ready,
    // managed launch, which stays green.
    const bool launchWarning = item->CtlID == IdSimplePlay &&
        (readiness.missingSidecar || editorBypass || (state && state->vpxInstallTableAction));
    /* The Backglass and Topper buttons read as status lights: Backglass is
     * green when the table has one beside it; Topper is green only when
     * the next launch will actually show a topper, amber while it is off
     * or unconfigured. */
    const bool backglassButton =
        (item->CtlID == kMaintainBackglass || item->CtlID == kMaintainTopper) &&
        state && !disabled;
    const bool backglassInstalled = backglassButton &&
        (item->CtlID == kMaintainTopper ? state->selectedTopperOn
                                        : state->selectedBackglassInstalled);
    const COLORREF backglassColor =
        backglassInstalled ? ui_style::color::successEdge : ui_style::color::warning;
    const COLORREF actionColor = launchWarning ? ui_style::color::warning
        : actionReady ? ui_style::color::success : ui_style::color::danger;
    const bool launch = item->CtlID == IdSimplePlay && game && actionReady && !launchWarning && !disabled;
    const bool onboarding = guidedSetup && state && !state->libraryAvailable();
    const bool highContrast = highContrastEnabled();
    wchar_t text[128]{};
    GetWindowTextW(item->hwndItem, text, static_cast<int>(std::size(text)));
    const bool add = guidedReady && state && state->libraryAvailable() && !disabled && !highContrast &&
        wcscmp(text, native::setup_selections::primaryActionLabel(
            native::setup_selections::PrimaryAction::AddGame)) == 0;
    const bool greenAction = launch || add;
    if (onboarding && !highContrast && ui_style::setup::action(*item, colors, true, hovered)) return;
    COLORREF fill = highContrast
        ? (selected || pressed ? GetSysColor(COLOR_HIGHLIGHT)
                               : GetSysColor(COLOR_BTNFACE))
        : ui_style::surface_style::actionFill(colors.button, colors.text, pressed || hovered);
    if (guidedSetup && !highContrast) {
        fill = guidedReady ? (hovered ? colors.group : colors.button) : ui_style::action::setupMissing;
        if (pressed) fill = guidedReady ? colors.selected
                                       : ui_style::action::setupMissingPressed;
    }
    if (logIn && !highContrast)
        fill = disabled ? ui_style::action::loginDisabled
                        : pressed ? ui_style::action::loginPressed : ui_style::action::login;
    if (item->CtlID == IdSimpleMoreInfo && selected && !highContrast)
        fill = pressed ? colors.selected : palette.primaryButton;
    if (onboarding && !highContrast)
        fill = disabled ? colors.button : ui_style::surface_style::actionFill(colors.accent, colors.well, pressed);
    if (backglassButton && !highContrast) {
        fill = blendColor(colors.well, backglassColor, hovered ? 18 : 9, 100);
        if (pressed) fill = blendColor(fill, ui_style::color::black, 3, 4);
    }
    if (editorToggle && !highContrast) {
        fill = editorChecked ? ui_style::color::successFill
                             : colors.selected;
        if (pressed) fill = blendColor(fill, ui_style::color::black, 3, 4);
    }
    if (mutedGameAction && !highContrast)
        fill = pressed ? ui_style::action::disabledPressed : ui_style::action::disabled;
    else if (gameAction && !highContrast) {
        fill = launchWarning ? ui_style::color::warningFill
            : actionReady ? ui_style::color::successFill : ui_style::color::dangerFill;
        if (pressed) fill = blendColor(fill, ui_style::color::black, 3, 4);
    }
    if (greenAction && !highContrast)
        fill = blendColor(colors.green, pressed ? colors.well : colors.text, pressed ? 20 : hovered ? 16 : 0, 100);
    if (item->CtlID == IdSimpleUpdate && state && !highContrast) {
        if (state->updateUiState == UpdateUiState::Available)
            fill = pressed ? ui_style::action::updatePressed : ui_style::action::update;
        else if (state->updateUiState == UpdateUiState::ReadyToRestart)
            fill = pressed
                ? blendColor(palette.primaryButton, ui_style::color::black, 1, 4)
                : palette.primaryButton;
    }
    if (item->CtlID == IdSimplePlay && state && state->vpxActionPulseStarted &&
        !highContrast && !disabled && !pressed) {
        const int level = kiki::native::vpx_next_step::pulseLevel(
            GetTickCount64() - state->vpxActionPulseStarted);
        fill = blendColor(fill, palette.primaryButton, level, 40);
    }
    const auto backdrop = highContrast ? GetSysColor(COLOR_WINDOW) :
        simpleTopbar ? colors.top : colors.well;
    const auto border = [&]() -> COLORREF {
        if (highContrast) return GetSysColor(COLOR_WINDOWTEXT);
        if (mutedGameAction) return ui_style::action::disabledEdge;
        if (editorChecked) return ui_style::color::successEdge;
        if (greenAction) return fill;
        if (gameAction) return actionColor;
        if (backglassButton) return blendColor(colors.well, backglassColor, 1, 3);
        if (onboarding) return fill;
        if (guidedSetup) return guidedReady ? colors.accent
                                            : ui_style::action::missingEdge;
        if (logIn) return disabled ? ui_style::action::loginDisabledEdge
                                   : ui_style::action::loginEdge;
        return hovered ? colors.muted : colors.line;
    };
    if (item->CtlID == IdSimpleDisplayScaling) wcscpy_s(text, L"Aa");
    if (item->CtlID == IdSimpleDisplayOrientation) wcscpy_s(text, L"\u21BB");
    RECT label = item->rcItem;
    const UINT dpi = GetDpiForWindow(item->hwndItem);
    const bool updateIndicator = item->CtlID == IdSimpleUpdate && hasAvailableUpdates(state) && !disabled;
    if (item->CtlID == IdSimpleUpdate && label.right-label.left < dpiPixels(dpi,168) &&
        wcscmp(text,L"Check for Updates") == 0) wcscpy_s(text,L"Updates");
    if (updateIndicator) label = native::update_availability::buttonContent(item->rcItem,dpi).label;
    SetBkMode(item->hDC, TRANSPARENT);
    SetTextColor(item->hDC, highContrast
        ? (disabled ? GetSysColor(COLOR_GRAYTEXT) :
           (selected || pressed ? GetSysColor(COLOR_HIGHLIGHTTEXT)
                                : GetSysColor(COLOR_BTNTEXT)))
        : (disabled ? (logIn ? ui_style::action::loginDisabledText : ui_style::action::disabledText)
                    : logIn ? colors.text
                    : item->CtlID == IdSimpleUpdate && state &&
                      (state->updateUiState == UpdateUiState::Available ||
                       state->updateUiState == UpdateUiState::ReadyToRestart)
                        ? ui_style::color::primaryText
                    : guidedSetup ? colors.text
                    : selected ? colors.accent : colors.text));
    if (mutedGameAction && !highContrast)
        SetTextColor(item->hDC, disabled ? colors.muted : colors.text);
    else if (gameAction && !highContrast)
        SetTextColor(item->hDC, launch ? colors.well : actionColor);
    else if (backglassButton && !highContrast)
        SetTextColor(item->hDC, backglassColor);
    else if (editorToggle && !highContrast)
        SetTextColor(item->hDC, editorChecked ? ui_style::color::successEdge
                                              : colors.text);
    if (guidedReady && !highContrast && !disabled)
        SetTextColor(item->hDC, add ? colors.well : colors.accent);
    if (onboarding && !highContrast && !disabled) SetTextColor(item->hDC, colors.well);
    const bool split = item->CtlID == IdSimplePlay && state && state->vpxSplitVisible && !mutedGameAction;
    if (split) label.right -= vpxSplitArrowWidth(dpi);
    const auto paintFace = [&](const wchar_t *caption = nullptr) {
        const float scale = dpi / 96.f;
        const auto &r = item->rcItem;
        const auto ink = GetTextColor(item->hDC);
        const auto edge = border();
        if (state && state->buttonRenderer.draw(item->hDC, r, scale, scale,
            [&](auto &target, auto &write) {
                ui_style::Surface2D face(target, write);
                const float width = (r.right-r.left)/scale, height = (r.bottom-r.top)/scale;
                if (!highContrast && simpleTopbar && item->CtlID != IdSimpleUpdate) {
                    drawNavigation(face, item->CtlID, text, width, height, colors, tab,
                                   selected, hovered, pressed, disabled);
                    return;
                }
                face.clear(backdrop);
                face.box(.5f, .5f, width-1, height-1, fill,
                         ui_style::surface_style::actionCorner, edge);
                if (!caption) return;
                const float cx = (label.left+label.right)/(2*scale);
                const float cy = (label.top+label.bottom)/(2*scale);
                if (editorToggle) {
                    face.text(label.left/scale, cy, caption, metrics::utility, ink, false,
                              DWRITE_TEXT_ALIGNMENT_LEADING, (label.right-label.left)/scale, 10);
                    return;
                }
                if (add) {
                    face.line(cx-49, cy, cx-39, cy, ink, 1.8f);
                    face.line(cx-44, cy-5, cx-44, cy+5, ink, 1.8f);
                }
                const bool emphasis = greenAction || onboarding;
                const float size = emphasis ? ui_style::surface_style::value :
                    ui_style::surface_style::secondary;
                face.text(cx + (add ? 10 : 0), cy, caption, size, ink, emphasis,
                          DWRITE_TEXT_ALIGNMENT_CENTER, (label.right-label.left)/scale - 12, 9);
            })) return;
        // Keep the control usable if Windows cannot create or bind a DC target.
        SetDCBrushColor(item->hDC, backdrop);
        FillRect(item->hDC, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        ui_style::fillSurface(item->hDC, r, fill, edge,
                              dpiPixels(dpi, 2 * ui_style::surface_style::actionCorner));
        if (caption) DrawTextW(item->hDC, caption, -1, &label,
            (editorToggle ? DT_LEFT : DT_CENTER) | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    };
    if (item->CtlID == IdSimpleMoreInfo) {
        paintFace();
        const UINT dpi = GetDpiForWindow(item->hwndItem);
        const int cx = (label.left + label.right) / 2, cy = (label.top + label.bottom) / 2;
        const int radius = dpiPixels(dpi, 10), stroke = std::max(1, dpiPixels(dpi, 2));
        const COLORREF ink = highContrast ? GetSysColor(COLOR_BTNTEXT) : ui_style::color::white;
        HPEN ring = CreatePen(PS_SOLID, stroke, ink);
        HBRUSH disc = CreateSolidBrush(ink);
        const auto previousPen = SelectObject(item->hDC, ring);
        const auto previousBrush = SelectObject(item->hDC, selected ? disc : GetStockObject(HOLLOW_BRUSH));
        Ellipse(item->hDC, cx-radius, cy-radius, cx+radius, cy+radius);
        const COLORREF mark = selected ? fill : ink;
        HBRUSH markBrush = CreateSolidBrush(mark);
        RECT dot{cx-stroke/2,cy-dpiPixels(dpi,6),cx+(stroke+1)/2,cy-dpiPixels(dpi,4)};
        FillRect(item->hDC,&dot,markBrush);
        RECT stem{cx-stroke/2,cy-dpiPixels(dpi,1),cx+(stroke+1)/2,cy+dpiPixels(dpi,6)};
        FillRect(item->hDC,&stem,markBrush);
        SelectObject(item->hDC,previousBrush); SelectObject(item->hDC,previousPen);
        DeleteObject(markBrush); DeleteObject(disc); DeleteObject(ring);
    } else if (item->CtlID == IdSimpleGallerySmaller || item->CtlID == IdSimpleGalleryFit ||
        item->CtlID == IdSimpleGalleryLarger) {
        paintFace();
        const UINT dpi = GetDpiForWindow(item->hwndItem);
        const int cx = (label.left + label.right) / 2, cy = (label.top + label.bottom) / 2;
        const int radius = dpiPixels(dpi, 7);
        HPEN iconPen = CreatePen(PS_SOLID, std::max(1, dpiPixels(dpi, 2)), GetTextColor(item->hDC));
        auto oldPen = SelectObject(item->hDC, iconPen);
        if (item->CtlID == IdSimpleGalleryFit) {
            for (int dx : {-1, 1}) for (int dy : {-1, 1}) {
                const int x = cx + dx * radius, y = cy + dy * radius;
                MoveToEx(item->hDC, x, y - dy * dpiPixels(dpi, 5), nullptr);
                LineTo(item->hDC, x, y); LineTo(item->hDC, x - dx * dpiPixels(dpi, 5), y);
            }
        } else {
            MoveToEx(item->hDC, cx - radius, cy, nullptr); LineTo(item->hDC, cx + radius, cy);
            if (item->CtlID == IdSimpleGalleryLarger) {
                MoveToEx(item->hDC, cx, cy - radius, nullptr); LineTo(item->hDC, cx, cy + radius);
            }
        }
        SelectObject(item->hDC, oldPen); DeleteObject(iconPen);
    } else if (item->CtlID == IdSimpleRefreshGame) {
        paintFace();
        const int cx = (label.left + label.right) / 2;
        const int cy = (label.top + label.bottom) / 2;
        const int radius = dpiPixels(dpi, 9), tip = dpiPixels(dpi, 5);
        HPEN iconPen = CreatePen(PS_SOLID, std::max(1, dpiPixels(dpi, 2)),
                                GetTextColor(item->hDC));
        const auto previousPen = SelectObject(item->hDC, iconPen);
        const int previousDirection = SetArcDirection(item->hDC, AD_CLOCKWISE);
        Arc(item->hDC, cx-radius, cy-radius, cx+radius, cy+radius,
            cx+radius, cy, cx, cy-radius);
        SetArcDirection(item->hDC, previousDirection);
        MoveToEx(item->hDC, cx, cy-radius-tip, nullptr);
        LineTo(item->hDC, cx+tip, cy-radius);
        LineTo(item->hDC, cx, cy-radius+tip);
        SelectObject(item->hDC, previousPen);
        DeleteObject(iconPen);
    } else if (item->CtlID == kMaintainOpenFolder) {
        paintFace();
        const UINT dpi = GetDpiForWindow(item->hwndItem);
        const int left = (label.left + label.right - dpiPixels(dpi, 22)) / 2;
        const int top = (label.top + label.bottom - dpiPixels(dpi, 18)) / 2;
        const auto point = [&](int x, int y) -> POINT {
            return {left + dpiPixels(dpi, x), top + dpiPixels(dpi, y)};
        };
        HPEN iconPen = CreatePen(PS_SOLID, std::max(1, dpiPixels(dpi, 2)), GetTextColor(item->hDC));
        HGDIOBJ priorPen = SelectObject(item->hDC, iconPen);
        HGDIOBJ priorBrush = SelectObject(item->hDC, GetStockObject(HOLLOW_BRUSH));
        const POINT back[] = {point(1, 16), point(1, 2), point(8, 2),
                              point(11, 5), point(20, 5), point(20, 7)};
        Polyline(item->hDC, back, static_cast<int>(std::size(back)));
        const POINT front[] = {point(1, 16), point(4, 7), point(22, 7), point(19, 16)};
        Polygon(item->hDC, front, static_cast<int>(std::size(front)));
        SelectObject(item->hDC, priorBrush);
        SelectObject(item->hDC, priorPen);
        DeleteObject(iconPen);
    } else if (item->CtlID == kMaintainOpenManual) {
        paintFace();
        // An open book: two pages meeting at the spine, two text lines each.
        const UINT dpi = GetDpiForWindow(item->hwndItem);
        const int left = (label.left + label.right - dpiPixels(dpi, 22)) / 2;
        const int top = (label.top + label.bottom - dpiPixels(dpi, 18)) / 2;
        const auto point = [&](int x, int y) -> POINT {
            return {left + dpiPixels(dpi, x), top + dpiPixels(dpi, y)};
        };
        HPEN iconPen = CreatePen(PS_SOLID, std::max(1, dpiPixels(dpi, 2)), GetTextColor(item->hDC));
        HGDIOBJ priorPen = SelectObject(item->hDC, iconPen);
        HGDIOBJ priorBrush = SelectObject(item->hDC, GetStockObject(HOLLOW_BRUSH));
        const POINT leftPage[] = {point(11, 3), point(9, 1), point(1, 1),
                                  point(1, 17), point(9, 17), point(11, 19)};
        Polyline(item->hDC, leftPage, static_cast<int>(std::size(leftPage)));
        const POINT rightPage[] = {point(11, 3), point(13, 1), point(21, 1),
                                   point(21, 17), point(13, 17), point(11, 19)};
        Polyline(item->hDC, rightPage, static_cast<int>(std::size(rightPage)));
        for (int y : {6, 10}) {
            const POINT leftLine[] = {point(4, y), point(8, y)};
            Polyline(item->hDC, leftLine, 2);
            const POINT rightLine[] = {point(14, y), point(18, y)};
            Polyline(item->hDC, rightLine, 2);
        }
        SelectObject(item->hDC, priorBrush);
        SelectObject(item->hDC, priorPen);
        DeleteObject(iconPen);
    } else if (item->CtlID == kMaintainBugs) {
        paintFace();
        const UINT dpi = GetDpiForWindow(item->hwndItem);
        const int left = (label.left + label.right - dpiPixels(dpi, 22)) / 2;
        const int top = (label.top + label.bottom - dpiPixels(dpi, 22)) / 2;
        const auto point = [&](int x, int y) -> POINT { return {left + dpiPixels(dpi,x), top + dpiPixels(dpi,y)}; };
        HPEN pen = CreatePen(PS_SOLID, std::max(1,dpiPixels(dpi,2)), GetTextColor(item->hDC));
        auto oldPen = SelectObject(item->hDC,pen);
        auto oldBrush = SelectObject(item->hDC,GetStockObject(HOLLOW_BRUSH));
        const auto line = [&](int x, int y, int a, int b) {
            const POINT points[] = {point(x,y),point(a,b)};
            Polyline(item->hDC,points,2);
        };
        for (int y : {8,12,16}) { line(2,y-1,7,y); line(15,y,20,y-1); }
        line(7,1,9,5); line(15,1,13,5);
        const auto a=point(6,5), b=point(16,21);
        Ellipse(item->hDC,a.x,a.y,b.x,b.y);
        line(7,9,15,9); line(11,10,11,20);
        SelectObject(item->hDC,oldBrush); SelectObject(item->hDC,oldPen); DeleteObject(pen);
    } else if (item->CtlID == kMaintainDriveTables) {
        paintFace();
        // The Google Drive mark: three parallelograms (green left, yellow
        // top, blue right) meeting at the centre of a 22x18 hexagon. High
        // contrast and the disabled state use the button's text colour so
        // the glyph never paints brand colours the theme cannot carry.
        const UINT dpi = GetDpiForWindow(item->hwndItem);
        const int left = (label.left + label.right - dpiPixels(dpi, 22)) / 2;
        const int top = (label.top + label.bottom - dpiPixels(dpi, 18)) / 2;
        const auto point = [&](int x, int y) -> POINT {
            return {left + dpiPixels(dpi, x), top + dpiPixels(dpi, y)};
        };
        const bool monochrome = highContrast || disabled;
        struct Piece { COLORREF color; POINT corners[4]; };
        const Piece pieces[] = {
            {ui_style::brand::driveGreen, {point(0, 11), point(4, 18), point(11, 11), point(6, 0)}},
            {ui_style::brand::driveYellow, {point(6, 0), point(16, 0), point(22, 11), point(11, 11)}},
            {ui_style::brand::driveBlue, {point(11, 11), point(22, 11), point(18, 18), point(4, 18)}},
        };
        for (const Piece &piece : pieces) {
            const COLORREF color = monochrome ? GetTextColor(item->hDC) : piece.color;
            HBRUSH pieceBrush = CreateSolidBrush(color);
            HPEN piecePen = CreatePen(PS_SOLID, 1, color);
            HGDIOBJ priorBrush = SelectObject(item->hDC, pieceBrush);
            HGDIOBJ priorPen = SelectObject(item->hDC, piecePen);
            Polygon(item->hDC, piece.corners, static_cast<int>(std::size(piece.corners)));
            SelectObject(item->hDC, priorPen);
            SelectObject(item->hDC, priorBrush);
            DeleteObject(piecePen);
            DeleteObject(pieceBrush);
        }
    } else if (editorToggle) {
        // A checkbox: the square carries a check while editor launch is on,
        // and the label reads left-aligned beside it.
        const UINT dpi = GetDpiForWindow(item->hwndItem);
        const int box = dpiPixels(dpi, 14);
        const int boxLeft = label.left + dpiPixels(dpi, 6);
        const int boxTop = (label.top + label.bottom - box) / 2;
        label.left = boxLeft + box + dpiPixels(dpi, 6);
        label.right -= dpiPixels(dpi, 4);
        paintFace(text);
        HPEN boxPen = CreatePen(PS_SOLID, std::max(1, dpiPixels(dpi, 2)),
                                GetTextColor(item->hDC));
        HGDIOBJ priorPen = SelectObject(item->hDC, boxPen);
        HGDIOBJ priorBrush =
            SelectObject(item->hDC, GetStockObject(HOLLOW_BRUSH));
        const int boxRadius = dpiPixels(dpi, 4);
        RoundRect(item->hDC, boxLeft, boxTop, boxLeft + box, boxTop + box,
                  boxRadius, boxRadius);
        if (editorChecked) {
            const POINT check[] = {
                {boxLeft + dpiPixels(dpi, 3), boxTop + dpiPixels(dpi, 7)},
                {boxLeft + dpiPixels(dpi, 6), boxTop + dpiPixels(dpi, 10)},
                {boxLeft + dpiPixels(dpi, 11), boxTop + dpiPixels(dpi, 4)}};
            Polyline(item->hDC, check, static_cast<int>(std::size(check)));
        }
        SelectObject(item->hDC, priorBrush);
        SelectObject(item->hDC, priorPen);
        DeleteObject(boxPen);
    } else {
        paintFace(text);
        if (split) paintVpxSplit(item, GetTextColor(item->hDC), &label);
    }
    if (updateIndicator) {
        BOOL motion=FALSE;
        const bool animate=!highContrast && SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&motion,0) && motion;
        const int intensity=animate?int(48+52*launchpad::dashboard::guidedSetupAuraOpacity(GetTickCount64(),0)):100;
        native::update_availability::paintDownloadIcon(item->hDC,
            native::update_availability::buttonContent(item->rcItem,dpi).icon,dpi,
            highContrast?GetTextColor(item->hDC):blendColor(fill,ui_style::color::success,intensity,100));
    }
    if (item->CtlID == kMaintainDriveTables) {
        const auto *table = selectedSimpleTable(state);
        if (table && hasAvailableUpdates(state, table->directory, true))
            native::update_availability::paintStatusDot(item->hDC,item->rcItem,dpi,
                palette.primaryButton,highContrast);
    }
    if (native::owner_draw_button::focusVisible(*item)) {
        RECT focus = item->rcItem;
        InflateRect(&focus, -dpiPixels(dpi,ui_style::button::focusInset), -dpiPixels(dpi,ui_style::button::focusInset));
        DrawFocusRect(item->hDC, &focus);
    }
}

}  // namespace kiki::gadget_app
