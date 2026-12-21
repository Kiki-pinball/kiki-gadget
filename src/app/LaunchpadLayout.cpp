#include "KikiGadgetOperations.h"
#include "StartupPresentation.h"
#include "modules/launchpad/dashboard/HeaderLayout.h"
#include "modules/launchpad/dashboard/GameCardActions.h"
#include "platform/windows/style/SurfaceStyle.h"
#include "platform/windows/WindowRedrawBatch.h"
#include "modules/launchpad/dashboard/LaunchpadDockLayout.h"
#include "modules/launchpad/dashboard/LibraryToolbarLayout.h"

namespace kiki::gadget_app {

HWND addPageControl(AppState *state, HFONT font, DWORD extended,
                    const wchar_t *kind, const wchar_t *text, DWORD style,
                    int id) {
    HWND control = addControl(state->window, font, extended, kind, text, style, id);
    state->pageControls.push_back({control});
    return control;
}

void moveControl(HWND window, int id, int x, int y, int width, int height) {
    HWND control = GetDlgItem(window, id);
    if (!control) return;
    const UINT dpi = GetDpiForWindow(window);
    MoveWindow(control, dpiPixels(dpi, x), dpiPixels(dpi, y),
               std::max(1, dpiPixels(dpi, width)),
               std::max(1, dpiPixels(dpi, height)), TRUE);
}

void roundControlWindow(HWND window, int id, int logicalRadius) {
    HWND control = GetDlgItem(window, id);
    if (!control) return;
    RECT client{};
    GetWindowRect(control, &client);
    OffsetRect(&client, -client.left, -client.top);
    const int radius = dpiPixels(GetDpiForWindow(control), logicalRadius);
    HRGN region = CreateRoundRectRgn(0, 0, client.right + 1,
                                     client.bottom + 1, radius, radius);
    if (!SetWindowRgn(control, region, FALSE)) DeleteObject(region);
}

void softenSimpleControl(HWND window, int id) {
    HWND control = GetDlgItem(window, id);
    if (!control) return;
    SetWindowLongPtrW(control, GWL_EXSTYLE,
                      GetWindowLongPtrW(control, GWL_EXSTYLE) &
                          ~static_cast<LONG_PTR>(WS_EX_CLIENTEDGE));
    kiki::native::text_input_style::apply(control);
    SetWindowPos(control, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                     SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

/* The dock row. Its right-aligned group packs the visible buttons, so it
 * is laid out again whenever showLaunchpad changes which buttons show,
 * not only when the window resizes. */
void layoutDock(AppState *state) {
    RECT client{};
    GetClientRect(state->window, &client);
    const int width = dpiLogical(state->dpi, client.right);
    const int height = dpiLogical(state->dpi, client.bottom);
    const auto dock = kiki::native::launchpad_dock::layout(width, height,
        selectedTableUsesKiki(state), state->secondScreenAvailable);
    const int ids[] = {IdSimpleOpenVpx, IdSimpleTableSetup, kMaintainTableAuthoring,
        IdSimpleOpenLogs, IdSimpleSecondScreen, IdSimpleDebugLogs, IdSimplePalette};
    for (size_t i = 0; i < dock.buttons.size(); ++i) {
        const auto &button = dock.buttons[i];
        moveControl(state->window, ids[i], button.x, button.y, button.width, 40);
        roundControlWindow(state->window, ids[i], 2 * kiki::native::ui_style::surface_style::actionCorner);
    }
}

void showLaunchpad(AppState *state) {
    kiki::native::WindowRedrawBatch redraw(state->window);
    const bool loading = startup_presentation::visible(state->startupLoading, state->setupState);
    if (loading || !state->libraryAvailable()) {
        // Welcome and repair share the same controls, without the library dock.
        for (const PageControl &control : state->pageControls) {
            const int id = GetDlgCtrlID(control.window);
            const bool chrome = id == IdSimpleWindowMinimize ||
                id == IdSimpleWindowMaximize || id == IdSimpleWindowClose;
            const bool setupAction = id == IdSimpleGuidedSetup || id == IdOpenLibrary || id == IdSimpleTroubleshooting;
            ShowWindow(control.window, chrome || (!loading && setupAction) ? SW_SHOWNA : SW_HIDE);
        }
        state->achievements.show(false);
        layoutControls(state);
        RedrawWindow(state->window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        return;
    }
    const bool gamesVisible = state->launchpadPage == LaunchpadPage::Games;
    const auto *selectedTable = selectedSimpleTable(state);
    const bool usesKiki = selectedTableUsesKiki(state);
    const bool pinFusion = selectedTable && selectedTable->integration == TableIntegration::PinFusion;
    for (const PageControl &control : state->pageControls) {
        const int id = GetDlgCtrlID(control.window);
        const bool tab = id == IdSimpleGamesTab ||
                         id == IdSimpleIcTab;
        const bool chrome = id == IdSimpleDisplayScaling || id == IdSimpleDisplayOrientation ||
                            id == IdSimpleWindowMinimize || id == IdSimpleWindowMaximize ||
                            id == IdSimpleWindowClose;
        const bool launchpad =
            id == IdSimpleTableList || id == IdSimpleAddGameCard || id == IdSimpleMoreInfo ||
            id == IdSimpleGallerySmaller || id == IdSimpleGalleryFit || id == IdSimpleGalleryLarger ||
            id == IdSimpleGuidedSetup || id == IdSimpleTroubleshooting ||
            id == IdSimpleUpdate ||
            (id == kMaintainGameUpdates && selectedTable) ||
            ((id == IdSimpleRefreshGame || id == kMaintainOpenFolder || id == kMaintainOpenManual ||
              id == kMaintainDriveTables || id == kMaintainBugs) &&
             selectedSimpleTable(state)) ||
            id == IdSimplePlay || id == IdSimpleRunRom ||
            id == IdSimpleEditorLaunch ||
            id == kMaintainBackglass || id == kMaintainTopper ||
            id == IdSimplePalette ||
            id == IdSimpleDebugLogs || id == IdSimpleSecondScreen ||
            id == IdSimpleOpenLogs || id == IdSimpleOpenVpx || id == kMaintainTableAuthoring || id == IdSimpleTableSetup ||
            id == IdSimplePaletteToggle ||
            id == IdSimpleWindowMinimize ||
            id == IdSimpleWindowMaximize || id == IdSimpleWindowClose;
        const bool visible = (tab || chrome || (launchpad && gamesVisible)) &&
            (id != kMaintainDriveTables || selectedGameHasDriveFolder(state)) &&
            (id != IdSimpleRunRom || !pinFusion) &&
            (id != IdSimpleSecondScreen || state->secondScreenAvailable) &&
            (usesKiki || (id != IdSimplePalette && id != IdSimpleDebugLogs &&
                id != kMaintainOpenManual));
        if (((GetWindowLongPtrW(control.window, GWL_STYLE) & WS_VISIBLE) != 0) != visible)
            ShowWindow(control.window, visible ? SW_SHOW : SW_HIDE);
    }
    SetWindowLongPtrW(GetDlgItem(state->window, IdSimpleGamesTab),
                      GWLP_USERDATA, gamesVisible ? 1 : 0);
    const bool insider = state->launchpadPage == LaunchpadPage::Insider;
    SetWindowLongPtrW(GetDlgItem(state->window, IdSimpleIcTab), GWLP_USERDATA, insider ? 1 : 0);
    state->achievements.show(insider);
    SetWindowTextW(GetDlgItem(state->window, IdSimplePaletteToggle),
                   launchpadPalette(state).label);
    // Selecting another integration can change the number of footer rows.
    // Reflow the gallery too, so a newly wrapped dock never covers its bottom.
    layoutControls(state);
    /* Invalidate only: the switch then paints each window once after this
     * message returns instead of forcing synchronous repaints. */
    RedrawWindow(state->window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void layoutControls(AppState *state) {
    kiki::native::WindowRedrawBatch redraw(state->window);
    RECT client{};
    GetClientRect(state->window, &client);
    const int width = dpiLogical(state->dpi, client.right);
    const int height = dpiLogical(state->dpi, client.bottom);
    moveControl(state->window, IdSimpleWindowMinimize, width - 178, 16, 46, 38);
    moveControl(state->window, IdSimpleWindowMaximize, width - 122, 16, 46, 38);
    moveControl(state->window, IdSimpleWindowClose, width - 66, 16, 46, 38);
    if (startup_presentation::visible(state->startupLoading, state->setupState)) return;
    if (!state->libraryAvailable()) {
        const auto row = state->setupState == SetupReadiness::NeedsRepair
            ? startup_presentation::repair(width, 70, height, state->setupDetail).actions
            : startup_presentation::setupActions(width, height);
        moveControl(state->window, IdOpenLibrary, row.setupX + row.setupWidth + row.gap, row.y, row.libraryWidth, row.height);
        moveControl(state->window, IdSimpleGuidedSetup, row.setupX, row.y, row.setupWidth, row.height);
        moveControl(state->window, IdSimpleTroubleshooting, row.settingsX, row.y, row.settingsWidth, row.height);
        for (int id : {IdSimpleGuidedSetup, IdOpenLibrary, IdSimpleTroubleshooting})
            roundControlWindow(state->window, id, 2 * kiki::native::ui_style::surface_style::actionCorner);
        return;
    }
    const auto header = kiki::launchpad::dashboard::header::layout(width);
    const int headerOffset = header.contentOffset;
    const int margin = 36;
        const int contentWidth = std::max(560, width - margin * 2);
        const int footerHeight = 6;
        const int dockHeight = kiki::native::launchpad_dock::height(width, selectedTableUsesKiki(state), state->secondScreenAvailable);
        const auto toolbar = kiki::launchpad::dashboard::library_toolbar::layout(
            width, state->workbench.showInstallationInfo);
        const int listTop = toolbar.galleryTop;
        moveControl(state->window, IdSimpleMoreInfo, width - margin - 44, toolbar.actionsTop, 44, 44);
        roundControlWindow(state->window, IdSimpleMoreInfo, 2 * kiki::native::ui_style::surface_style::actionCorner);
        SetWindowLongPtrW(GetDlgItem(state->window, IdSimpleMoreInfo), GWLP_USERDATA,
            state->workbench.showInstallationInfo ? 1 : 0);
        SetWindowTextW(GetDlgItem(state->window, IdSimpleMoreInfo),
            state->workbench.showInstallationInfo ? L"Hide installation information" : L"Show installation information");
        const int dockY = height - footerHeight - dockHeight - 18;
        const int availableHeight = std::max(180, dockY - listTop - 18);
        const int cardGap = 18;
        const int cardWidth = std::max(1, (contentWidth - cardGap * 2) / 3);
        const int tableHeight = availableHeight;
        const int tableGalleryWidth = width < 1050 ? (contentWidth - cardGap) / 2 : cardWidth * 2 + cardGap;
        const int selectedCardX = margin + tableGalleryWidth + cardGap;
        moveControl(state->window, IdSimpleTableList,
                    margin, listTop, tableGalleryWidth, tableHeight);
        roundControlWindow(state->window, IdSimpleTableList, 24);
        const int addGameCardWidth =
            contentWidth - tableGalleryWidth - cardGap;
        const int addGameCardHeight = tableHeight;
        moveControl(state->window, IdSimpleAddGameCard,
                    selectedCardX, listTop,
                    addGameCardWidth, addGameCardHeight);
        roundControlWindow(state->window, IdSimpleAddGameCard, 24);
        moveControl(state->window, kMaintainGameUpdates,
            selectedCardX + addGameCardWidth - 84, listTop + 24, 64, 22);
        roundControlWindow(state->window, kMaintainGameUpdates, 10);
        SetWindowPos(GetDlgItem(state->window, kMaintainGameUpdates), HWND_TOP, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        const startup_presentation::SetupActions row{width-margin-56-206, width-margin-56-206-12-44, toolbar.actionsTop};
        moveControl(state->window, IdSimpleGuidedSetup, row.setupX, row.y, row.setupWidth, row.height);
        // The region matches the painted face's radius exactly, or slivers
        // of backdrop show at the corners outside the rounded face.
        roundControlWindow(state->window, IdSimpleGuidedSetup, 2 * kiki::native::ui_style::surface_style::actionCorner);
        moveControl(state->window, IdSimpleTroubleshooting, row.settingsX, row.y, row.settingsWidth, row.height);
        roundControlWindow(state->window, IdSimpleTroubleshooting, 2 * kiki::native::ui_style::surface_style::actionCorner);
        // Icon-only gallery sizing shares the existing action area; no extra row.
        int sizeX = toolbar.actionsLeft;
        for (int id : {IdSimpleGallerySmaller, IdSimpleGalleryFit, IdSimpleGalleryLarger}) {
            moveControl(state->window, id, sizeX, toolbar.actionsTop + 4, 36, 36);
            roundControlWindow(state->window, id, 2 * kiki::native::ui_style::surface_style::actionCorner);
            sizeX += 42;
        }
        // Run ROM and Run in VPX sit at the bottom of the
        // selected-game panel; the dock keeps the remaining actions.
        const int cardX = selectedCardX;
        const int cardBottom = listTop + addGameCardHeight;
        const auto actions = kiki::native::game_card_actions::layout(
            cardX, cardBottom, addGameCardWidth, selectedGameHasDriveFolder(state),
            selectedTableUsesKiki(state));
        const auto place = [&](int id, const auto &rect) {
            moveControl(state->window, id, rect.x, rect.y, rect.width, rect.height);
            roundControlWindow(state->window, id, 2 * kiki::native::ui_style::surface_style::actionCorner);
        };
        place(kMaintainBackglass, actions.media[0]);
        place(kMaintainTopper, actions.media[1]);
        constexpr int utilities[] = {kMaintainDriveTables, kMaintainBugs, kMaintainOpenManual,
                                     kMaintainOpenFolder, IdSimpleRefreshGame};
        static_assert(std::size(utilities) == actions.utilities.size());
        for (size_t i = 0; i < std::size(utilities); ++i) place(utilities[i], actions.utilities[i]);
        place(IdSimpleEditorLaunch, actions.editor);
        place(IdSimpleRunRom, actions.launch[0]);
        place(IdSimplePlay, actions.launch[1]);
        // Keep the panel's action buttons above the panel so they stay
        // visible and clickable over the owner-draw card.
        for (int id : std::array<int, 10>{kMaintainBugs, IdSimpleRefreshGame, IdSimpleRunRom, IdSimplePlay,
                                         IdSimpleEditorLaunch,
                                         kMaintainBackglass,
                                         kMaintainTopper,
                                         kMaintainDriveTables,
                                         kMaintainOpenFolder,
                                         kMaintainOpenManual})
            SetWindowPos(GetDlgItem(state->window, id), HWND_TOP, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        layoutDock(state);
        // Runtime options moved to the Setup window; hide the old inline box.
        ShowWindow(GetDlgItem(state->window, IdSimpleRuntimeOptions), SW_HIDE);
        const auto headerControl = [&](int id, const auto &r) {
            moveControl(state->window, id, r.x, r.y, r.width, r.height);
        };
        headerControl(IdSimpleUpdate, header.updates);
        headerControl(IdSimplePaletteToggle, header.palette);
        headerControl(IdSimpleDisplayScaling, header.scaling);
        headerControl(IdSimpleDisplayOrientation, header.orientation);
        headerControl(IdSimpleGamesTab, header.tabs[0]);
        headerControl(IdSimpleIcTab, header.tabs[1]);
        state->achievements.layout(
            dpiPixels(state->dpi, margin), dpiPixels(state->dpi, 86 + headerOffset),
            dpiPixels(state->dpi, contentWidth),
            dpiPixels(state->dpi, std::max(120, height - 86 - headerOffset - footerHeight)));
        return;
}

}  // namespace kiki::gadget_app
