#include "WorkspaceWindowOperations.h"
#include "platform/windows/WindowRedrawBatch.h"
#include "platform/windows/style/SpecialtyColors.h"
#include "platform/windows/InputMonitor.h"

namespace kiki::native::workspace {

void releaseRequestedSwitches(Context *context) {
    if (!context) return;
    while (!context->romPressed.empty()) releaseRomControl(context, *context->romPressed.begin());
    KillTimer(context->window, kSwitchPulseTimer);
    std::set<std::wstring> requested = context->heldSwitches;
    requested.insert(context->pulsingSwitches.begin(),
                     context->pulsingSwitches.end());
    context->heldSwitches.clear();
    context->pulsingSwitches.clear();
    for (const auto &manualId : requested)
        switchAction(context, manualId.c_str(), false, false);
}

LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wParam,
                           LPARAM lParam) {
    auto *context = reinterpret_cast<Context *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        context = reinterpret_cast<Context *>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(context));
        context->window = window;
        return TRUE;
    }
    if (!context) return DefWindowProcW(window, message, wParam, lParam);

    switch (message) {
        case WM_CONTEXTMENU:
            if (context->kind == Kind::SecondDisplay) {
                POINT position{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                if (position.x == -1 && position.y == -1) { position = {20, 20}; ClientToScreen(window, &position); }
                showSecondDisplayRotationMenu(context, position); return 0;
            }
            break;
        case WM_KEYDOWN:
            if (usesNativeFrame(context->kind) && !bindings::capturing() &&
                context->owner->runtime && context->owner->runtime->running()) {
                const bool modified = (GetKeyState(VK_CONTROL) | GetKeyState(VK_MENU) |
                    GetKeyState(VK_SHIFT) | GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) < 0;
                const auto action = quick_switch::displayKeyAction(static_cast<unsigned>(wParam),
                    (lParam & (LPARAM(1) << 30)) != 0, modified);
                if (action) { tapQuickSwitch(context, *action); return 0; }
            }
            break;
        case WM_KILLFOCUS:
            if (context->kind == Kind::Rom && IsChild(window, reinterpret_cast<HWND>(wParam))) break;
            if (usesNativeFrame(context->kind)) releaseRequestedSwitches(context);
            break;
        case WM_SHOWWINDOW:
            if (usesNativeFrame(context->kind)) {
                if (!wParam) detachDisplayWindow(context);
                else InvalidateRect(window, nullptr, FALSE);
            }
            if (wParam && context->kind == Kind::Palette) updatePaletteGame(context);
            break;
        case WM_ACTIVATE:
            if (LOWORD(wParam) != WA_INACTIVE) {
                // A Toolkit button press activates the Toolkit first; the
                // press rule needs the window that was in front before it.
                if (context->kind == Kind::Palette)
                    context->owner->activatedFrom = reinterpret_cast<HWND>(lParam);
                if (usesPlayfieldView(context->kind) ||
                    context->kind == Kind::Topper ||
                    context->kind == Kind::Expression)
                    loadPlayfield(context);
                if (context->kind == Kind::Topper) refreshTopperRuntimeControls(context);
            }
            break;
        case WM_CREATE:
            createWorkspaceControls(context);
            if (context->kind == Kind::SecondDisplay)
                AppendMenuW(GetSystemMenu(window, FALSE), MF_STRING,
                    kSecondDisplayRotationCommand, L"Screen rotation...");
            return 0;
        case WM_NCCALCSIZE:
            /* The tool windows retain WS_CAPTION for taskbar and accessibility
             * identity, while their custom header continues to own the full
             * client area. ROM presentation modes keep native frame rules. */
            if (!usesNativeFrame(context->kind) && wParam) return 0;
            break;
        case WM_NCHITTEST:
            return workspaceHitTest(context, wParam, lParam);
        case WM_SIZE:
            if (usesNativeFrame(context->kind)) {
                detachDisplayWindow(context);
                if (wParam != SIZE_MINIMIZED) InvalidateRect(window, nullptr, FALSE);
            }
            layoutWindowChildren(window, [&] { layout(context); });
            return 0;
        case WM_GETMINMAXINFO: {
            auto *limits = reinterpret_cast<MINMAXINFO *>(lParam);
            if (context->kind == Kind::Switches) {
                limits->ptMinTrackSize.x = scaled(window, 720);
                limits->ptMinTrackSize.y = scaled(window, 440);
            } else if (context->kind == Kind::Playtests) {
                limits->ptMinTrackSize.x = scaled(window, 720);
                limits->ptMinTrackSize.y = scaled(window, 540);
            } else if (context->kind == Kind::Palette) {
                limits->ptMinTrackSize.x = scaled(
                    window, toolkit_layout::metrics(context->paletteCollapsed).width);
                limits->ptMinTrackSize.y = scaled(
                    window, toolkit_layout::metrics(context->paletteCollapsed).height);
            }
            return 0;
        }
        case WM_DPICHANGED: {
            const RECT *suggested = reinterpret_cast<const RECT *>(lParam);
            SetWindowPos(window, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top,
                         SWP_NOACTIVATE | SWP_NOZORDER);
            tool_chrome::refreshChildFonts(window);
            layout(context);
            return 0;
        }
        case WM_PAINT:
            paintWorkspaceWindow(context);
            return 0;
        case WM_DRAWITEM: {
            const auto *item = reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
            if (item->CtlType == ODT_COMBOBOX)
                tool_chrome::drawComboItem(item, toolTheme(context));
            else
                drawWorkspaceButton(item);
            return TRUE;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            HDC device = reinterpret_cast<HDC>(wParam);
            const ToolTheme theme = toolTheme(context);
            const int controlId =
                GetDlgCtrlID(reinterpret_cast<HWND>(lParam));
            SetTextColor(device,
                         controlId == IdTopperOverrideWarning
                             ? kiki::native::ui_style::color::warning
                             : controlId == IdPaletteClock
                                 ? theme.muted : theme.text);
            SetBkColor(device, theme.background);
            return reinterpret_cast<LRESULT>(context->background);
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            HDC device = reinterpret_cast<HDC>(wParam);
            const ToolTheme theme = toolTheme(context);
            SetTextColor(device, theme.text);
            SetBkColor(device, theme.panel);
            return reinterpret_cast<LRESULT>(context->edit);
        }
        case WM_HSCROLL:
            if ((context->kind == Kind::Lights ||
                 context->kind == Kind::Topper ||
                 context->kind == Kind::Expression ||
                 context->kind == Kind::Mechanisms) &&
                reinterpret_cast<HWND>(lParam) ==
                    GetDlgItem(window, IdPlayfieldBloom)) {
                context->bloomPercent = static_cast<int>(SendMessageW(
                    GetDlgItem(window, IdPlayfieldBloom), TBM_GETPOS, 0, 0));
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            }
            break;
        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            if (context->kind == Kind::Rom) {
                if (HIWORD(wParam) == BN_CLICKED) pressRomControl(context, id);
                return 0;
            }
            if (handlePaletteCommand(context, id, wParam) ||
                handleToolCommand(context, id, wParam) ||
                handlePlaytestCommand(context, id, wParam))
                return 0;
            handleSwitchCommand(context, id);
            return 0;
        }
        case WM_LBUTTONDOWN:
            if (handleWorkspacePointerDown(context, lParam)) return 0;
            break;
        case WM_TIMER:
            if (context->kind == Kind::Rom && context->romPressed.count(static_cast<int>(wParam))) {
                releaseRomControl(context, static_cast<int>(wParam));
                return 0;
            }
            if (wParam == kSwitchPulseTimer) {
                KillTimer(window, kSwitchPulseTimer);
                const std::set<std::wstring> pulsing =
                    context->pulsingSwitches;
                context->pulsingSwitches.clear();
                for (const auto &manualId : pulsing)
                    switchAction(context, manualId.c_str(), false, false);
                return 0;
            }
            break;
        case WM_NOTIFY: {
            auto *tip = reinterpret_cast<NMTTDISPINFOW *>(lParam);
            if (context->kind == Kind::Palette && tip && tip->hdr.code == TTN_GETDISPINFOW &&
                (tip->uFlags & TTF_IDISHWND)) {
                GetWindowTextW(reinterpret_cast<HWND>(tip->hdr.idFrom), tip->szText, 80);
                return 0;
            }
            LRESULT result = 0;
            if (handleWorkspaceNotify(context, lParam, &result)) return result;
            break;
        }
        case WM_SYSCOMMAND:
            if (context->kind == Kind::SecondDisplay && (wParam & 0xFFF0) == kSecondDisplayRotationCommand) {
                POINT position{}; GetCursorPos(&position);
                showSecondDisplayRotationMenu(context, position); return 0;
            }
            if ((wParam & 0xFFF0) == tool_chrome::kAlwaysOnTopCommand) {
                context->owner->setPinned(
                    context, !context->owner->isPinned(context));
                return 0;
            }
            return DefWindowProcW(window, message, wParam, lParam);
        case WM_CLOSE: {
            const auto started = GetTickCount64();
            // ROM close posts a session stop. closeAll saves its placement once.
            if (context->kind != Kind::Rom) context->owner->savePlacement(context);
            if (context->kind == Kind::Switches || usesNativeFrame(context->kind))
                releaseRequestedSwitches(context);
            if (context->kind == Kind::Playtests && (context->playtestAwaitingRom ||
                (context->playtestRunner && context->playtestRunner->running())))
                stopPlaytest(
                    context, L"Stopped because the Playtests window closed.");
            ShowWindow(window, SW_HIDE);
            if (context->kind == Kind::Rom)
                PostMessageW(context->owner->mainWindow,
                             kRomWindowClosedMessage, 0, 0);
            const auto elapsed = GetTickCount64() - started;
            if (elapsed >= 100)
                context->owner->logLine(L"window close elapsed_ms=" + std::to_wstring(elapsed));
            return 0;
        }
        case WM_DESTROY:
            detachDisplayWindow(context);
            context->romControls = false;
            context->romControlsHeight = 0;
            context->playtestAwaitingRom = false;
            if (context->kind == Kind::Switches || usesNativeFrame(context->kind))
                releaseRequestedSwitches(context);
            if (context->kind == Kind::Playtests)
                releasePlaytestSwitches(context);
            if (context->background) DeleteObject(context->background);
            if (context->edit) DeleteObject(context->edit);
            releaseRomBackbuffer(context);
            context->background = nullptr;
            context->edit = nullptr;
            context->fpsTooltip = nullptr;
            context->window = nullptr;
            return 0;
        default:
            return DefWindowProcW(window, message, wParam, lParam);
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace kiki::native::workspace
