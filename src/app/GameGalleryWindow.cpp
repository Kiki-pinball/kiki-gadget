#include "TableActions.h"
#include "LaunchpadStyle.h"
#include "modules/runtime/host/LinkedPlatforms.h"
#include "platform/windows/style/ControlSurface.h"
#include "platform/windows/PopupMenu.h"
#include "platform/windows/MenuGroups.h"
#include "platform/windows/style/SemanticColors.h"
#include "platform/windows/dialogs/TextInputStyle.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "GameMaintenancePolicy.h"
#include "PlatformMenuOptions.h"
#include "GallerySizing.h"
#include "modules/launchpad/dashboard/GameSearch.h"
#include "modules/runtime/launch/RomLaunch.h"

namespace kiki::gadget_app {

void invalidateGameUpdateBadges(AppState *state) {
    const auto window = GetDlgItem(state->window, IdSimpleTableList);
    if (!window || !IsWindowVisible(window)) return;
    for (size_t index = 0; index < state->tables.size(); ++index) {
        RECT badge = availableUpdateBadgeRect(galleryCardRect(window, static_cast<int>(index)), state->dpi);
        InvalidateRect(window, &badge, FALSE);
    }
}


namespace {
constexpr int kGallerySearch = 1;
constexpr int kGalleryClear = 2;
constexpr int kGalleryInlineClear = 3;

RECT galleryCountBounds(HWND window) {
    RECT client{}; GetClientRect(window, &client);
    const UINT dpi = GetDpiForWindow(window);
    const bool compact = client.right < dpiPixels(dpi, 420);
    const int right = client.right - dpiPixels(dpi, 18 + (compact ? 44 : 62) + 8);
    return {right - dpiPixels(dpi, compact ? 72 : 124), dpiPixels(dpi, 12),
            right, dpiPixels(dpi, 44)};
}

void updateGalleryClearButtons(HWND window) {
    const auto *view = galleryView(window);
    if (!view) return;
    const bool hasText = GetWindowTextLengthW(view->search) > 0;
    ShowWindow(GetDlgItem(window, kGalleryClear), hasText ? SW_SHOWNA : SW_HIDE);
    ShowWindow(GetDlgItem(window, kGalleryInlineClear), hasText ? SW_SHOWNA : SW_HIDE);
    kiki::native::text_input_style::reserveTrailingSpace(view->search, hasText ? 20 : 0);
    InvalidateRect(view->search, nullptr, FALSE);
}

void drawSearchClear(const DRAWITEMSTRUCT *item) {
    namespace style = kiki::native::ui_style;
    const bool contrast = highContrastEnabled();
    HBRUSH background = CreateSolidBrush(contrast ? GetSysColor(COLOR_WINDOW) : style::color::field);
    FillRect(item->hDC, &item->rcItem, background);
    DeleteObject(background);
    const UINT dpi = GetDpiForWindow(item->hwndItem);
    const int arm = dpiPixels(dpi, 4);
    const int cx = (item->rcItem.left + item->rcItem.right) / 2;
    const int cy = (item->rcItem.top + item->rcItem.bottom) / 2;
    HPEN pen = CreatePen(PS_SOLID, std::max(1, dpiPixels(dpi, 1)),
        contrast ? GetSysColor(COLOR_WINDOWTEXT) : style::color::fieldText);
    const auto previous = SelectObject(item->hDC, pen);
    MoveToEx(item->hDC, cx-arm, cy-arm, nullptr); LineTo(item->hDC, cx+arm+1, cy+arm+1);
    MoveToEx(item->hDC, cx-arm, cy+arm, nullptr); LineTo(item->hDC, cx+arm+1, cy-arm-1);
    SelectObject(item->hDC, previous); DeleteObject(pen);
    if (item->itemState & ODS_FOCUS) {
        RECT focus = item->rcItem;
        InflateRect(&focus, -dpiPixels(dpi, 2), -dpiPixels(dpi, 2));
        DrawFocusRect(item->hDC, &focus);
    }
}

LRESULT CALLBACK gallerySearchKeys(HWND window, UINT message, WPARAM wParam,
                                   LPARAM lParam, UINT_PTR, DWORD_PTR) {
    if (message == WM_NCPAINT) {
        // Keep the shared native edit's padding and input behavior; only its
        // gallery frame is rounded, matching the window region set at layout.
        auto *state = reinterpret_cast<AppState *>(GetWindowLongPtrW(GetParent(window), GWLP_USERDATA));
        if (state) {
            RECT outer{}, client{};
            GetWindowRect(window,&outer); GetClientRect(window,&client);
            MapWindowPoints(window,nullptr,reinterpret_cast<POINT *>(&client),2);
            OffsetRect(&client,-outer.left,-outer.top); OffsetRect(&outer,-outer.left,-outer.top);
            HDC dc=GetWindowDC(window);
            if (!dc) return 0;
            ExcludeClipRect(dc,client.left,client.top,client.right,client.bottom);
            const auto colors = launchpadColors(state);
            const bool contrast = highContrastEnabled();
            const auto fill = contrast ? GetSysColor(COLOR_WINDOW) : native::ui_style::color::field;
            const auto edge = contrast ? GetSysColor(COLOR_WINDOWTEXT)
                : GetFocus() == window ? colors.accent : colors.line;
            const UINT dpi = GetDpiForWindow(window);
            native::ui_style::drawPanel(dc, outer, dpi, colors.well, fill, edge, dpiPixels(dpi, 20));
            ReleaseDC(window, dc);
            return 0;
        }
    }
    if (message == WM_GETDLGCODE && (wParam == VK_ESCAPE || wParam == VK_RETURN))
        return DLGC_WANTALLKEYS;
    if (message == WM_KEYDOWN && wParam == VK_ESCAPE) {
        SetWindowTextW(window, L"");
        return 0;
    }
    if (message == WM_KEYDOWN && wParam == VK_RETURN) {
        SetFocus(GetParent(window));
        return 0;
    }
    if (message == WM_CHAR && (wParam == VK_ESCAPE || wParam == VK_RETURN)) return 0;
    return DefSubclassProc(window, message, wParam, lParam);
}

void layoutGallerySearch(HWND window) {
    auto *view = galleryView(window);
    if (!view) return;
    RECT client{}; GetClientRect(window, &client);
    const int dpi = GetDpiForWindow(window);
    const int margin = dpiPixels(dpi, 18);
    const int top = dpiPixels(dpi, 12);
    const RECT count = galleryCountBounds(window);
    const int searchWidth = std::max(1L, count.left - dpiPixels(dpi, 12) - margin);
    MoveWindow(view->search, margin, top, searchWidth, dpiPixels(dpi, 32), TRUE);
    const int clearWidth = dpiPixels(dpi, client.right < dpiPixels(dpi, 420) ? 44 : 62);
    MoveWindow(GetDlgItem(window, kGalleryClear), client.right - margin - clearWidth,
               top, clearWidth, dpiPixels(dpi, 32), TRUE);
    SetWindowPos(GetDlgItem(window, kGalleryInlineClear), HWND_TOP,
        margin + searchWidth - dpiPixels(dpi, 28), top + dpiPixels(dpi, 4),
        dpiPixels(dpi, 24), dpiPixels(dpi, 24), SWP_NOACTIVATE);
    kiki::native::tool_chrome::refreshChildFonts(window);
    updateGalleryClearButtons(window);
    roundControlWindow(window, kGallerySearch, 20);
}

constexpr wchar_t kMenuTooltipProperty[] = L"KikiRunningRomMenuTooltip";

void explainLockedGameSelection(AppState *state) {
    if ((state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy())) {
        appendStatus(state, L"Preparing game saves. Wait for preparation to finish before switching games.");
        return;
    }
    kiki::native::notice::show(state->window,
        L"A ROM is running. Stop the ROM before switching games. You can still right-click the current game to see its available actions.",
        L"ROM is running", MB_OK | MB_ICONINFORMATION);
}

class RunningMenuTooltip {
public:
    explicit RunningMenuTooltip(HWND owner) : owner_(owner) {
        window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE,
            TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
            owner, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!window_) return;
        TOOLINFOW info{};
        info.cbSize = sizeof(info);
        info.uFlags = TTF_TRACK | TTF_ABSOLUTE;
        info.hwnd = owner;
        info.uId = 1;
        info.lpszText = const_cast<wchar_t *>(kRunningRomSettingNotice);
        SendMessageW(window_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&info));
        SendMessageW(window_, TTM_SETMAXTIPWIDTH, 0, dpiPixels(GetDpiForWindow(owner), 340));
        SetPropW(owner, kMenuTooltipProperty, window_);
    }
    ~RunningMenuTooltip() {
        RemovePropW(owner_, kMenuTooltipProperty);
        if (window_) DestroyWindow(window_);
    }
private:
    HWND owner_;
    HWND window_ = nullptr;
};
}  // namespace

LRESULT CALLBACK gameGalleryProcedure(HWND window, UINT message,
                                      WPARAM wParam, LPARAM lParam) {
    auto *state = reinterpret_cast<AppState *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    const auto selection = [&]() {
        return static_cast<int>(GetWindowLongPtrW(window, 0));
    };
    // Startup and library refresh set LB_SETCURSEL directly. Only a user
    // moving to another card should request a table update.
    const auto selectCard = [&](int index) {
        const bool changed = index != selection();
        SendMessageW(window, LB_SETCURSEL, index, 0);
        SendMessageW(GetParent(window), WM_COMMAND, MAKEWPARAM(IdSimpleTableList, LBN_SELCHANGE),
                     reinterpret_cast<LPARAM>(window));
        if (changed && selection() == index) checkSelectedTableUpdates(state);
    };
    if (auto *view = galleryView(window); view && state &&
        (message == WM_LBUTTONDOWN || message == WM_LBUTTONUP || message == WM_MOUSEMOVE ||
         message == WM_MOUSELEAVE || message == WM_CAPTURECHANGED)) {
        updateGalleryScroll(window);
        int next = view->scrollbar.position;
        if (view->scrollbar.pointer(window, message, lParam, &next)) {
            scrollGallery(window, next);
            return 0;
        }
    }
    switch (message) {
        case WM_CREATE: {
            auto *view = new GalleryView;
            if (!SetPropW(window, kGalleryViewProperty, view)) { delete view; return -1; }
            namespace chrome = kiki::native::tool_chrome;
            view->search = chrome::addChild(window, GetModuleHandleW(nullptr), L"EDIT", L"",
                WS_TABSTOP | WS_CLIPSIBLINGS | ES_AUTOHSCROLL, kGallerySearch);
            SendMessageW(view->search, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Search games..."));
            SendMessageW(view->search, EM_SETLIMITTEXT, 256, 0);
            SetWindowSubclass(view->search, gallerySearchKeys, 1, 0);
            SetWindowLongPtrW(window, GWL_EXSTYLE, GetWindowLongPtrW(window, GWL_EXSTYLE) | WS_EX_CONTROLPARENT);
            chrome::addChild(window, GetModuleHandleW(nullptr), L"BUTTON", L"Clear", WS_TABSTOP, kGalleryClear);
            chrome::addChild(window, GetModuleHandleW(nullptr), L"BUTTON", L"Clear search",
                WS_TABSTOP | WS_CLIPSIBLINGS, kGalleryInlineClear);
            SetWindowLongPtrW(window, GWL_STYLE, GetWindowLongPtrW(window, GWL_STYLE) | WS_CLIPCHILDREN);
            layoutGallerySearch(window);
            return 0;
        }
        case WM_COMMAND:
            if (auto *view = galleryView(window)) {
                if (LOWORD(wParam) == kGalleryClear || LOWORD(wParam) == kGalleryInlineClear) {
                    SetWindowTextW(view->search, L"");
                    SetFocus(view->search);
                    return 0;
                }
                if (LOWORD(wParam) == kGallerySearch && HIWORD(wParam) == EN_CHANGE) {
                    wchar_t query[257]{};
                    GetWindowTextW(view->search, query, 257);
                    view->query = kiki::launchpad::dashboard::normalizedGameSearch(query);
                    updateGalleryClearButtons(window);
                    view->scrollbar.position = 0;
                    updateGalleryScroll(window);
                    repositionGalleryConfigurationTooltips(window);
                    InvalidateRect(window, nullptr, FALSE);
                    return 0;
                }
            }
            break;
        case WM_CTLCOLOREDIT:
            if (state) {
                SetTextColor(reinterpret_cast<HDC>(wParam), highContrastEnabled() ? GetSysColor(COLOR_WINDOWTEXT) : kiki::native::ui_style::color::fieldText);
                SetBkColor(reinterpret_cast<HDC>(wParam), highContrastEnabled() ? GetSysColor(COLOR_WINDOW) : kiki::native::ui_style::color::field);
                return reinterpret_cast<LRESULT>(state->editBrush);
            }
            break;
        case WM_DRAWITEM:
            if (wParam == kGalleryInlineClear) {
                drawSearchClear(reinterpret_cast<DRAWITEMSTRUCT *>(lParam));
                return TRUE;
            }
            kiki::native::tool_chrome::drawStandardButton(reinterpret_cast<DRAWITEMSTRUCT *>(lParam),
                kiki::native::tool_chrome::rememberedTheme(window), 0, 0);
            return TRUE;
        case WM_MOUSEWHEEL: {
            auto *view = galleryView(window);
            if (!view) return 0;
            view->wheel += GET_WHEEL_DELTA_WPARAM(wParam);
            const int steps = view->wheel / WHEEL_DELTA;
            view->wheel %= WHEEL_DELTA;
            if (GET_KEYSTATE_WPARAM(wParam) & MK_CONTROL) {
                if (steps) resizeGalleryCards(state, steps);
            } else scrollGallery(window, view->scrollbar.position - steps * dpiPixels(GetDpiForWindow(window), 72));
            return 0;
        }
        case WM_MENUSELECT: {
            HWND tooltip = static_cast<HWND>(GetPropW(window, kMenuTooltipProperty));
            if (!tooltip) break;
            const UINT flags = HIWORD(wParam);
            const bool explain = state && (state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()) || state->runtime->running()) &&
                flags != 0xffff && !(flags & MF_POPUP) &&
                gameSettingLockedDuringRom(LOWORD(wParam));
            TOOLINFOW info{};
            info.cbSize = sizeof(info);
            info.hwnd = window;
            info.uId = 1;
            if (explain) {
                POINT point{};
                GetCursorPos(&point);
                SendMessageW(tooltip, TTM_TRACKPOSITION, 0,
                    MAKELPARAM(point.x + dpiPixels(state->dpi,16), point.y + dpiPixels(state->dpi,22)));
            }
            SendMessageW(tooltip, TTM_TRACKACTIVATE, explain,
                         reinterpret_cast<LPARAM>(&info));
            return 0;
        }
        case LB_RESETCONTENT:
            if (auto *view = galleryView(window)) view->scrollbar.position = 0;
            SetWindowLongPtrW(window, 0, -1);
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        case LB_ADDSTRING:
            InvalidateRect(window, nullptr, FALSE);
            return state && !state->tables.empty()
                ? static_cast<LRESULT>(state->tables.size() - 1) : 0;
        case LB_GETCOUNT:
            return state ? static_cast<LRESULT>(state->tables.size()) : 0;
        case LB_GETCURSEL:
            return selection() >= 0 ? selection() : LB_ERR;
        case LB_SETCURSEL: {
            const int requested = static_cast<int>(wParam);
            if (!state || requested < 0 ||
                static_cast<size_t>(requested) >= state->tables.size()) {
                SetWindowLongPtrW(window, 0, -1);
                InvalidateRect(window, nullptr, FALSE);
                return LB_ERR;
            }
            SetWindowLongPtrW(window, 0, requested);
            ensureGallerySelectionVisible(window);
            InvalidateRect(window, nullptr, FALSE);
            return requested;
        }
        case LB_GETTEXTLEN:
            if (!state || wParam >= state->tables.size()) return LB_ERR;
            return static_cast<LRESULT>(dashboardDisplayName(state, wParam).size());
        case LB_GETTEXT:
            if (!state || wParam >= state->tables.size() || !lParam)
                return LB_ERR;
            {
                const std::wstring label = dashboardDisplayName(state, wParam);
                wcscpy(reinterpret_cast<wchar_t *>(lParam), label.c_str());
                return static_cast<LRESULT>(label.size());
            }
        case LB_GETITEMRECT: {
            if (!state || wParam >= state->tables.size() || !lParam)
                return LB_ERR;
            *reinterpret_cast<RECT *>(lParam) =
                galleryCardRect(window, static_cast<int>(wParam));
            return 0;
        }
        case LB_SETITEMHEIGHT:
        case LB_SETCOLUMNWIDTH:
            return 0;
        case WM_GETDLGCODE:
            return DLGC_WANTARROWS | DLGC_WANTCHARS;
        case WM_KEYDOWN:
            if (state && (GetKeyState(VK_CONTROL) & 0x8000)) {
                if (wParam == 'F') { SetFocus(galleryView(window)->search); return 0; }
                if (wParam == VK_ADD || wParam == VK_OEM_PLUS) { resizeGalleryCards(state, 1); return 0; }
                if (wParam == VK_SUBTRACT || wParam == VK_OEM_MINUS) { resizeGalleryCards(state, -1); return 0; }
                if (wParam == '0' || wParam == VK_NUMPAD0) { resizeGalleryCards(state, 0); return 0; }
            }
            if (state && !state->tables.empty() &&
                (wParam == VK_LEFT || wParam == VK_RIGHT ||
                 wParam == VK_UP || wParam == VK_DOWN ||
                 wParam == VK_HOME || wParam == VK_END)) {
                auto *view = galleryView(window);
                if (!view || view->visible.empty()) return 0;
                const auto found = std::find(view->visible.begin(), view->visible.end(), selection());
                int next = found == view->visible.end() ? 0 : static_cast<int>(found - view->visible.begin());
                const int columns = galleryColumns(window);
                if (found != view->visible.end()) {
                    if (wParam == VK_LEFT) --next;
                    if (wParam == VK_RIGHT) ++next;
                    if (wParam == VK_UP) next -= columns;
                    if (wParam == VK_DOWN) next += columns;
                }
                if (wParam == VK_HOME) next = 0;
                if (wParam == VK_END)
                    next = static_cast<int>(view->visible.size()) - 1;
                next = std::clamp(
                    next, 0, static_cast<int>(view->visible.size()) - 1);
                next = view->visible[next];
                if ((state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()) || state->runtime->running()) && next != selection()) {
                    explainLockedGameSelection(state);
                    return 0;
                }
                selectCard(next);
                return 0;
            }
            break;
        case WM_CONTEXTMENU:
            if (state && (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy())) return 0;
            if (state && !state->tables.empty()) {
                POINT screenPoint{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                int index = selection();
                if (screenPoint.x != -1 || screenPoint.y != -1) {
                    POINT clientPoint = screenPoint;
                    ScreenToClient(window, &clientPoint);
                    index = -1;
                    for (int candidate = 0;
                         static_cast<size_t>(candidate) < state->tables.size();
                         ++candidate) {
                        const RECT card = galleryCardRect(window, candidate);
                        if (PtInRect(&card, clientPoint) && clientPoint.y >= galleryViewport(window).top && clientPoint.y < galleryViewport(window).bottom) {
                            index = candidate;
                            break;
                        }
                    }
                }
                if (index < 0 || static_cast<size_t>(index) >=
                                     state->tables.size())
                    return 0;
                if ((state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()) || state->runtime->running()) && index != selection()) {
                    explainLockedGameSelection(state);
                    return 0;
                }
                if (index != selection()) selectCard(index);
                const auto &table = state->tables[static_cast<size_t>(index)];
                if (screenPoint.x == -1 && screenPoint.y == -1) {
                    const RECT card = galleryCardRect(window, index);
                    if (IsRectEmpty(&card)) return 0;
                    screenPoint = POINT{card.left + dpiPixels(state->dpi, 24), card.top + dpiPixels(state->dpi, 24)};
                    ClientToScreen(window, &screenPoint);
                }
                constexpr UINT prepareGame = 48291;
                HMENU menu = CreatePopupMenu();
                if (!menu) return 0;
                const auto *presentation = dashboardPresentation(
                    state, static_cast<size_t>(index));
                AppendMenuW(menu, MF_STRING, kMaintainRename,
                            L"Rename dashboard item...");
                AppendMenuW(menu,
                            MF_STRING |
                                (presentation && presentation->favorite
                                     ? MF_CHECKED : MF_UNCHECKED),
                            kMaintainFavorite, L"Favorite");
                AppendMenuW(menu, MF_STRING, kMaintainFindArtwork, L"Find card image...");
                AppendMenuW(menu, MF_STRING, kMaintainChooseArtwork,
                            L"Choose card image...");
                AppendMenuW(menu,
                            MF_STRING |
                                (presentation && !presentation->artworkPath.empty()
                                     ? MF_ENABLED : MF_GRAYED),
                            kMaintainRemoveArtwork, L"Remove card image");
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, kMaintainOpenFolder,
                            L"Open game folder");
                AppendMenuW(menu,
                            MF_STRING | (table.tableFiles.empty()
                                             ? MF_GRAYED : MF_ENABLED),
                            kMaintainChooseTable, L"Choose VPX table...");
                const auto *savedTable = gameSelection(state, table, false);
                AppendMenuW(menu, MF_STRING |
                    (savedTable && savedTable->manualTableSelection ? MF_ENABLED : MF_GRAYED),
                    kMaintainAutomaticTable, state->workbench.newerTablePreference == L"always"
                        ? L"Use automatic selection" : L"Use global table-selection setting");
                AppendMenuW(menu, MF_STRING, kMaintainGameUpdates, L"Update game...");
                appendTableUpdateNotificationsMenu(state, menu);
                AppendMenuW(menu, MF_STRING, kMaintainBugs, L"Bugs");
                AppendMenuW(menu, MF_STRING, kMaintainTableType, L"Table type...");
                AppendMenuW(menu, MF_STRING, kMaintainTableAuthoring, L"Table Guidance...");
                if (table.integration == TableIntegration::Kiki) {
                    AppendMenuW(menu, MF_STRING, kMaintainRadiumScenes,
                                L"Open Radium scenes...");
                    if (!table.standaloneExtractedRoot)
                        AppendMenuW(menu, MF_STRING, kMaintainMoveStorage, L"Move ROM or save folder...");
                    AppendMenuW(menu, MF_STRING, kMaintainChooseRom,
                                L"Choose installed ROM...");
                    AppendMenuW(menu,
                                MF_STRING |
                                    (table.standaloneExtractedRoot
                                         ? MF_GRAYED : MF_ENABLED),
                                kMaintainExtract, L"Install game files...");
                    AppendMenuW(
                        menu,
                        MF_STRING |
                            (table.standaloneExtractedRoot
                                 ? MF_ENABLED : MF_GRAYED),
                        kMaintainConfigureVpx, L"Configure for VPX...");
                    const auto effectiveIni = kiki::native::managed_vpx::existingTableSidecar(
                        selectedTableFile(state, table));
                    AppendMenuW(menu,
                                MF_STRING |
                                    (kiki::native::regularFile(effectiveIni)
                                         ? MF_ENABLED : MF_GRAYED),
                                kMaintainRepair, L"Repair Kiki setup");
                    const bool debug = kiki::native::regularFile(effectiveIni) &&
                        kiki::native::maintenance::readIniBoolean(
                            effectiveIni, "Plugin.Kiki", "Debug", false);
                    AppendMenuW(menu,
                                MF_STRING |
                                    (kiki::native::regularFile(effectiveIni)
                                         ? MF_ENABLED : MF_GRAYED) |
                                    (debug ? MF_CHECKED : MF_UNCHECKED),
                                kMaintainDebug, L"Debug logs");
                    AppendMenuW(menu, MF_STRING, kMaintainRuntimeOptions,
                                L"Game startup settings...");
                    const auto platform = inspectRootForListing(
                        state, selectedRomRoot(state, table)).runtime.platform;
                    if (kiki::native::linked::hasExtraOptions(platform)) {
                        namespace launch = kiki::native::rom_launch;
                        for (const auto &item : platformMenuOptions)
                            AppendMenuW(menu, MF_STRING | (launch::effectiveRuntimeOption(
                                state->workbench, savedTable, item.option) ? MF_CHECKED : MF_UNCHECKED),
                                item.command, launch::runtimeOptionLabel(item.option));
                    }
                    if (inspectRootForListing(state, selectedRomRoot(state, table))
                            .runtime.platform == "spike2") {
                        namespace launch = kiki::native::rom_launch;
                        const auto option = launch::RuntimeOption::Spike2Serialized;
                        AppendMenuW(menu, MF_STRING |
                            (launch::effectiveRuntimeOption(state->workbench,
                                savedTable, option) ? MF_CHECKED : MF_UNCHECKED),
                            kMaintainSpike2Serialized, launch::runtimeOptionLabel(option));
                        const bool direct = launch::effectiveRuntimeOption(state->workbench,
                            savedTable, launch::RuntimeOption::Spike2DirectVideo);
                        AppendMenuW(menu, MF_STRING | (!direct ? MF_CHECKED : MF_UNCHECKED),
                            kMaintainVideoGstreamer, L"Video: GStreamer");
                        AppendMenuW(menu, MF_STRING | (direct ? MF_CHECKED : MF_UNCHECKED),
                            kMaintainVideoDirect, L"Video: Direct (FFmpeg, default)");
                        for (UINT id : {kMaintainVideoGstreamer, kMaintainVideoDirect}) {
                            MENUITEMINFOW radio{};
                            radio.cbSize = sizeof(radio);
                            radio.fMask = MIIM_FTYPE; radio.fType = MFT_RADIOCHECK;
                            SetMenuItemInfoW(menu, id, FALSE, &radio);
                        }
                    }
                    /* The topper choice mirrors Game startup settings so it is
                     * changeable without reopening the Topper tool. */
                    const std::wstring topperSource =
                        selectedTopperSourceForMenu(state);
                    const auto topperItem = [&](int id, const wchar_t *label,
                                                const std::wstring &value) {
                        AppendMenuW(menu,
                                    MF_STRING |
                                        ((topperSource == value ||
                                          (topperSource == L"image" && value == L"video"))
                                             ? MF_CHECKED : MF_UNCHECKED),
                                    id, label);
                    };
                    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                    topperItem(kMaintainTopperAuto, L"Topper: automatic", L"");
                    topperItem(kMaintainTopperKiki, L"Topper: use the Kiki topper",
                               L"kiki");
                    topperItem(kMaintainTopperDownloaded,
                               L"Topper: use the installed download", L"video");
                    topperItem(kMaintainTopperOff, L"Topper: off", L"off");
                    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                }
                AppendMenuW(menu, MF_STRING, kMaintainRemove,
                            L"Remove from Kiki library");
                if (HMENU grouped = CreatePopupMenu()) {
                    namespace groups = kiki::native::menu_groups;
                    groups::move(menu, grouped, {kMaintainFavorite, kMaintainOpenFolder, kMaintainChooseTable, kMaintainGameUpdates});
                    AppendMenuW(grouped, MF_SEPARATOR, 0, nullptr);
                    groups::group(menu, grouped, L"Library appearance", {kMaintainRename, kMaintainFindArtwork, kMaintainChooseArtwork, kMaintainRemoveArtwork});
                    groups::group(menu, grouped, L"Game files and setup", {kMaintainAutomaticTable, kMaintainChooseRom, kMaintainMoveStorage, kMaintainExtract, kMaintainConfigureVpx, kMaintainTableType});
                    groups::group(menu, grouped, L"Topper source", {kMaintainTopperAuto, kMaintainTopperKiki, kMaintainTopperDownloaded, kMaintainTopperOff});
                    groups::move(menu, grouped, {kMaintainTableAuthoring});
                    groups::group(menu, grouped, L"Advanced tools", {kMaintainRuntimeOptions, kMaintainRadiumScenes, kMaintainDebug, kMaintainRepair, 0, kMaintainSpike2Serialized, kMaintainVideoGstreamer, kMaintainVideoDirect,
                    });
                    groups::move(menu, grouped, {0, kToggleTableUpdateNotifications});
                    AppendMenuW(grouped, MF_SEPARATOR, 0, nullptr);
                    groups::move(menu, grouped, {kMaintainRemove});
                    DestroyMenu(menu);
                    menu = grouped;
                }
                if ((state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()) || state->runtime->running()))
                    kiki::native::menu_groups::disable(menu, gameSettingLockedDuringRom);
                if (const auto *prepareLabel = kiki::table_actions::label();
                    prepareLabel && !state->runtime->running() && !state->romStart.busy() &&
                    !state->managedVpxProcess && !state->vpxLaunchPreparation.busy() &&
                    !selectedTableFile(state, table).empty())
                    AppendMenuW(menu, MF_STRING, prepareGame, prepareLabel);
                RunningMenuTooltip tooltip(window);
                using Popup = kiki::native::PopupMenu;
                const auto icon = [](UINT id) {
                    using Icon = Popup::Icon;
                    switch (id) {
                        case kMaintainFavorite: return Icon::Star;
                        case kMaintainOpenFolder: return Icon::Folder;
                        case kMaintainChooseTable: return Icon::Table;
                        case kMaintainGameUpdates: return Icon::Update;
                        case kMaintainRename: return Icon::Image;
                        case kMaintainAutomaticTable: return Icon::Files;
                        case kMaintainTopperAuto: return Icon::Display;
                        case kMaintainTableAuthoring: return Icon::Book;
                        case kMaintainRuntimeOptions:
                        case kMaintainRadiumScenes:
                        case kMaintainDebug:
                        case kMaintainRepair: return Icon::Sliders;
                        case kToggleTableUpdateNotifications: return Icon::Bell;
                        case kMaintainRemove: return Icon::Remove;
                        default: return Icon::None;
                    }
                };
                const int command = Popup(window, menu, state->workbench.launchpadPalette, icon).choose(screenPoint);
                if (command == prepareGame) {
                    if (!chooseTableAction(state, window, findVpxExecutable(state), selectedTableFile(state, table)))
                        MessageBoxW(window, L"Another game is being prepared. Try again when it finishes.",
                                    L"Game preparation", MB_ICONINFORMATION);
                    return 0;
                }
                if (command)
                    PostMessageW(GetParent(window), WM_COMMAND,
                                 MAKEWPARAM(command, 0), 0);
                return 0;
            }
            break;
        case WM_LBUTTONUP:
            if (state) {
                SetFocus(window);
                POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                for (int index = 0;
                     static_cast<size_t>(index) < state->tables.size(); ++index) {
                    RECT card = galleryCardRect(window, index);
                    if (PtInRect(&card, point) && point.y >= galleryViewport(window).top && point.y < galleryViewport(window).bottom) {
                        if ((state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()) || state->runtime->running()) && index != selection()) {
                            explainLockedGameSelection(state);
                            return 0;
                        }
                        selectCard(index);
                        RECT badge = availableUpdateBadgeRect(card, state->dpi);
                        if (PtInRect(&badge, point)) showAvailableUpdates(state, state->tables[index].directory);
                        break;
                    }
                }
                return 0;
            }
            break;
        case WM_DPICHANGED_AFTERPARENT:
        case WM_SIZE:
            layoutGallerySearch(window);
            ensureGallerySelectionVisible(window);
            repositionGalleryConfigurationTooltips(window);
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        case WM_DESTROY: {
            delete galleryView(window);
            RemovePropW(window, kGalleryViewProperty);
            HWND tooltip = reinterpret_cast<HWND>(
                GetWindowLongPtrW(window, sizeof(LONG_PTR) * 2));
            if (tooltip) DestroyWindow(tooltip);
            SetWindowLongPtrW(window, sizeof(LONG_PTR) * 2, 0);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            updateGalleryScroll(window);
            if (state) {
                auto *view = galleryView(window);
                const auto theme = kiki::native::tool_theme::forPalette(state->workbench.launchpadPalette);
                kiki::native::tool_chrome::rememberTheme(window, theme);
                if (view) kiki::native::text_input_style::setTheme(view->search, theme);
            }
            kiki::native::tool_chrome::paintBuffered(window, [&](HDC device, const RECT &client) {
            const auto colors = launchpadColors(state);
            HBRUSH background = CreateSolidBrush(colors.well);
            FillRect(device, &client, background);
            DeleteObject(background);
            const RECT viewport = galleryViewport(window);
            const int saved = SaveDC(device);
            IntersectClipRect(device, viewport.left, viewport.top, viewport.right, viewport.bottom);
            if (state) {
                for (int index = 0;
                     static_cast<size_t>(index) < state->tables.size(); ++index) {
                    const RECT card = galleryCardRect(window, index);
                    RECT visible{};
                    if (!IntersectRect(&visible, &card, &client)) continue;
                    DRAWITEMSTRUCT item{};
                    item.CtlID = IdSimpleTableList;
                    item.itemID = static_cast<UINT>(index);
                    item.itemState = index == selection() ? ODS_SELECTED : 0;
                    item.hwndItem = window;
                    item.hDC = device;
                    item.rcItem = card;
                    drawTableItem(&item);
                    if (hasAvailableUpdates(state, state->tables[index].directory)) paintAvailableUpdateBadge(state, device, card);
                }
            }
            if (auto *view = galleryView(window)) {
                view->scrollbar.paint(device, GetDpiForWindow(window),
                    {colors.well, colors.group, colors.line, colors.accent});
            }
            if (auto *view = galleryView(window); state && view && !view->query.empty() && view->visible.empty()) {
                const auto oldFont = SelectObject(device, state->font);
                SetBkMode(device, TRANSPARENT);
                SetTextColor(device, highContrastEnabled() ? GetSysColor(COLOR_WINDOWTEXT) : colors.muted);
                RECT empty = viewport;
                DrawTextW(device, L"No games match your search", -1, &empty, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                SelectObject(device, oldFont);
            }
            RestoreDC(device, saved);
            if (state) {
                RECT loading = client;
                loading.bottom = viewport.top;
                HBRUSH fill = CreateSolidBrush(colors.well);
                FillRect(device, &loading, fill);
                DeleteObject(fill);
                loading = galleryCountBounds(window);
                const bool contrast=highContrastEnabled();
                const auto oldFont=SelectObject(device,state->smallFont);
                SetBkMode(device, TRANSPARENT);
                SetTextColor(device, contrast ? GetSysColor(COLOR_BTNTEXT) : colors.text);
                const auto *view = galleryView(window);
                std::wstring status = state->libraryRefresh.busy() ? L"Updating..." :
                    view && !view->query.empty() ? std::to_wstring(view->visible.size()) + L" of " +
                        std::to_wstring(state->tables.size()) + L" games" : std::to_wstring(state->tables.size()) + L" games";
                DrawTextW(device, status.c_str(), -1, &loading,
                    DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                SelectObject(device, oldFont);
            }
            });
            return 0;
        }
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace kiki::gadget_app
