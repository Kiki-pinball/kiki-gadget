#include "UiStrings.h"
#include "LaunchpadStyle.h"
#include "platform/windows/OwnerDrawButton.h"

namespace kiki::gadget_app {
namespace {
LRESULT CALLBACK trackButtonHover(HWND window, UINT msg, WPARAM wp, LPARAM lp,
                                  UINT_PTR id, DWORD_PTR) {
    if (msg == WM_MOUSEMOVE && !GetPropW(window, kButtonHover)) {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
        if (TrackMouseEvent(&track)) {
            SetPropW(window, kButtonHover, reinterpret_cast<HANDLE>(1));
            InvalidateRect(window, nullptr, FALSE);
        }
    } else if (msg == WM_MOUSELEAVE || msg == WM_NCDESTROY || (msg == WM_ENABLE && !wp)) {
        if (RemovePropW(window, kButtonHover) && msg != WM_NCDESTROY)
            InvalidateRect(window, nullptr, FALSE);
        if (msg == WM_NCDESTROY) RemoveWindowSubclass(window, trackButtonHover, id);
    }
    return DefSubclassProc(window, msg, wp, lp);
}
}  // namespace

void createControls(AppState *state) {
    HWND window = state->window;
    state->dpi = GetDpiForWindow(window);
    createFonts(state);
    createThemeBrushes(state);

    auto pageButton = [&](const wchar_t *text, int id) {
        HWND button = addPageControl(state, state->font, 0, L"BUTTON", text,
                                     BS_OWNERDRAW | WS_TABSTOP, id);
        SetWindowSubclass(button, trackButtonHover, 1, 0);
        return button;
    };
    auto pageEdit = [&](int id, bool multiline = false,
                        bool readOnly = false) {
        DWORD style = WS_TABSTOP | (multiline ? ES_MULTILINE | ES_AUTOVSCROLL |
                                      WS_VSCROLL : ES_AUTOHSCROLL);
        if (readOnly) style |= ES_READONLY;
        return addPageControl(state, state->font, WS_EX_CLIENTEDGE,
                              L"EDIT", L"", style, id);
    };
    auto pageLabel = [&](const wchar_t *text, int id) {
        return addPageControl(state, state->smallFont, 0, L"STATIC", text,
                              SS_LEFT, id);
    };

    pageButton(L"↻", IdSimpleRefresh);
    HWND gameGallery = addPageControl(
        state, state->font, 0, kGameGalleryClass, L"",
        WS_TABSTOP, IdSimpleTableList);
    SetWindowLongPtrW(gameGallery, GWLP_USERDATA,
                      reinterpret_cast<LONG_PTR>(state));
    SetWindowLongPtrW(gameGallery, 0, -1);
    SetWindowLongPtrW(gameGallery, sizeof(LONG_PTR), 0);
    HWND galleryTooltip = CreateWindowExW(
        WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
        WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
        gameGallery, nullptr, GetModuleHandleW(nullptr), nullptr);
    SetWindowLongPtrW(gameGallery, sizeof(LONG_PTR) * 2,
                      reinterpret_cast<LONG_PTR>(galleryTooltip));
    SetWindowLongPtrW(gameGallery, sizeof(LONG_PTR) * 3, 0);
    if (galleryTooltip) {
        SetWindowPos(galleryTooltip, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        SendMessageW(galleryTooltip, TTM_SETMAXTIPWIDTH, 0,
                     dpiPixels(state->dpi, 320));
    }
    pageButton(L"", IdSimpleAddGameCard);
    pageButton(L"Update", kMaintainGameUpdates);
    // Icon buttons on the selected-game card explain themselves on hover.
    const auto iconButton = [&](const wchar_t *tooltipText, int id) {
        HWND button = pageButton(tooltipText, id);
        HWND tooltip = CreateWindowExW(
            WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
            WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
            window, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (tooltip) {
            TOOLINFOW info{};
            info.cbSize = sizeof(info);
            info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
            info.hwnd = window;
            info.uId = reinterpret_cast<UINT_PTR>(button);
            info.lpszText = const_cast<wchar_t *>(tooltipText);
            SendMessageW(tooltip, TTM_ADDTOOLW, 0,
                         reinterpret_cast<LPARAM>(&info));
        }
        return button;
    };
    iconButton(L"Show or hide installation information", IdSimpleMoreInfo);
    iconButton(L"Smaller game icons (Ctrl+-)", IdSimpleGallerySmaller);
    iconButton(L"Fit all games (Ctrl+0)", IdSimpleGalleryFit);
    iconButton(L"Larger game icons (Ctrl++)", IdSimpleGalleryLarger);
    iconButton(L"Refresh game: newer tables or match filename to folder", IdSimpleRefreshGame);
    iconButton(L"Open game folder", kMaintainOpenFolder);
    iconButton(L"Open the service manual", kMaintainOpenManual);
    iconButton(L"Get a table from Kiki's Google Drive", kMaintainDriveTables);
    iconButton(L"Bugs", kMaintainBugs);
    HWND simpleDetail = addPageControl(state, state->font, 0,
                                       kDetailClass, L"", 0,
                                       IdSimpleTableDetail);
    SetWindowLongPtrW(simpleDetail, GWLP_USERDATA,
                      reinterpret_cast<LONG_PTR>(state));
    pageButton(ui_text::runInVpx, IdSimplePlay);
    /* The launch-mode checkbox above the primary actions: unchecked keeps
     * the frontend-style direct "-play" launch; checked opens the table in
     * the VPX editor for table authors. drawButton paints the check. */
    HWND editorLaunch = addPageControl(
        state, state->smallFont, 0, L"BUTTON", ui_text::editorLaunch,
        BS_OWNERDRAW | WS_TABSTOP, IdSimpleEditorLaunch);
    HWND editorLaunchTip = CreateWindowExW(
        WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
        WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
        window, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (editorLaunchTip) {
        TOOLINFOW info{};
        info.cbSize = sizeof(info);
        info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        info.hwnd = window;
        info.uId = reinterpret_cast<UINT_PTR>(editorLaunch);
        info.lpszText = const_cast<wchar_t *>(ui_text::editorLaunchHelp);
        SendMessageW(editorLaunchTip, TTM_SETMAXTIPWIDTH, 0,
                     dpiPixels(state->dpi, 320));
        SendMessageW(editorLaunchTip, TTM_ADDTOOLW, 0,
                     reinterpret_cast<LPARAM>(&info));
    }
    pageButton(L"Run ROM", IdSimpleRunRom);
    pageButton(L"Backglass", kMaintainBackglass);
    /* refreshSelectedTopperState keeps the label truthful per game. */
    pageButton(L"Topper: Off", kMaintainTopper);
    pageButton(L"Toolkit", IdSimplePalette);
    pageButton(L"Choose table...", IdSimpleTableFileBrowse);
    pageButton(L"Choose ROM...", IdSimpleRomRootBrowse);
    HWND romMode = addPageControl(state, state->font, 0,
                                  L"COMBOBOX", L"",
                                  CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL,
                                  IdSimpleRomMode);
    for (const wchar_t *mode : {L"Resizable", L"Borderless", L"Fullscreen",
                                L"Borderless fullscreen", L"Specific size"})
        SendMessageW(romMode, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(mode));
    pageEdit(IdSimpleRomWidth);
    pageEdit(IdSimpleRomHeight);
    pageLabel(L"VPX 10.9.0 status", IdSimpleVpxStatus);
    pageButton(L"VPX...", IdSimpleVpxBrowse);
    pageButton(L"Debug logs: Off", IdSimpleDebugLogs);
    /* syncSecondScreenToggle shows this only while a running ROM publishes a
     * second screen, and keeps the label truthful. */
    pageButton(L"2nd Screen: Off", IdSimpleSecondScreen);
    HWND runtimeOptions = pageEdit(IdSimpleRuntimeOptions, true);
    SendMessageW(runtimeOptions, EM_SETLIMITTEXT, 65535, 0);
    SendMessageW(runtimeOptions, EM_SETCUEBANNER, TRUE,
                 reinterpret_cast<LPARAM>(L"Runtime options, one per line"));
    pageButton(L"Open logs", IdSimpleOpenLogs);
    pageButton(L"Open Visual Pinball", IdSimpleOpenVpx);
    pageButton(L"Table Setup", IdSimpleTableSetup);
    pageButton(L"Table Guidance", kMaintainTableAuthoring);
    pageButton(L"Guided Setup", IdSimpleGuidedSetup);
    pageButton(L"Open Library", IdOpenLibrary);
    pageButton(L"⚙", IdSimpleTroubleshooting);
    SetWindowTextW(iconButton(L"Check for updates. Right-click or Shift-click for more options.",
                              IdSimpleUpdate), L"Check for Updates");
    pageButton(L"Kiki Purple", IdSimplePaletteToggle);
    iconButton(L"Toggle display scaling; right-click to configure", IdSimpleDisplayScaling);
    iconButton(L"Toggle display orientation; right-click to configure", IdSimpleDisplayOrientation);
    pageButton(L"\u2212", IdSimpleWindowMinimize);
    pageButton(L"\u25a1", IdSimpleWindowMaximize);
    pageButton(L"\u00d7", IdSimpleWindowClose);
    pageButton(L"Games", IdSimpleGamesTab);
    pageButton(L"Insider Connected", IdSimpleIcTab);
    for (int id : {IdSimpleTableList,
                   IdSimpleRomWidth, IdSimpleRomHeight,
                   IdSimpleRuntimeOptions})
        softenSimpleControl(window, id);

    setControlText(window, IdSimpleRuntimeOptions,
                   state->workbench.runtimeOptions);
    setControlText(window, IdSimpleRomWidth,
                   std::to_wstring(state->workbench.romWidth));
    setControlText(window, IdSimpleRomHeight,
                   std::to_wstring(state->workbench.romHeight));
    const int romModeIndex = state->workbench.romPresentation == L"borderless" ? 1 :
        state->workbench.romPresentation == L"fullscreen" ? 2 :
        state->workbench.romPresentation == L"borderless-fullscreen" ? 3 :
        state->workbench.romPresentation == L"specific-size" ? 4 : 0;
    SendMessageW(romMode, CB_SETCURSEL, romModeIndex, 0);
    writeSettingsToControls(state);
    setRunningUi(state, false);
    layoutControls(state);
    showLaunchpad(state);
}

}  // namespace kiki::gadget_app
