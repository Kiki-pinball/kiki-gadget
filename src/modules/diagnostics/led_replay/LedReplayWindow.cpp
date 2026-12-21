#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "platform/windows/ApplicationIcon.h"

#include "LedReplayWindowDetail.h"
#include "platform/windows/WindowRedrawBatch.h"
#include "LedFadeTraceWindow.h"
#include <filesystem>
#include "core/Json.h"
#include "modules/workspace/tooling/LayoutViewActions.h"

#include "modules/workspace/presentation/WorkspaceWindowTitle.h"

namespace kiki::native::led_replay_window {
namespace detail {

LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wParam,
                           LPARAM lParam) {
    auto *state = reinterpret_cast<Window::Impl *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        state = reinterpret_cast<Window::Impl *>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(state));
        state->window = window;
        return TRUE;
    }
    if (!state) return DefWindowProcW(window, message, wParam, lParam);
    switch (message) {
        case WM_CREATE: {
            state->brushes.update(state->palette());
            tool_chrome::applyFrame(window, state->brushes.theme());
            tool_chrome::addAlwaysOnTopMenuItem(window);
            state->createControls();
            state->loadPlayfield();
            state->layout();
            return 0;
        }
        case WM_NCCALCSIZE:
            if (wParam) return 0;
            break;
        case WM_NCHITTEST:
            return tool_chrome::hitTest(
                window, lParam, kHeaderControls.data(), kHeaderControls.size());
        case WM_GETMINMAXINFO: {
            auto *limits = reinterpret_cast<MINMAXINFO *>(lParam);
            limits->ptMinTrackSize.x = tool_chrome::scaled(
                window, kPlacementDefaults.minimumWidth);
            limits->ptMinTrackSize.y = tool_chrome::scaled(
                window, kPlacementDefaults.minimumHeight);
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(wParam) != WA_INACTIVE && !state->replayGame.profile.empty()) {
                state->loadPlayfield();
                InvalidateRect(window, nullptr, FALSE);
            }
            break;
        case WM_SIZE:
            layoutWindowChildren(window, [&] { state->layout(); });
            return 0;
        case WM_DPICHANGED: {
            const auto *suggested = reinterpret_cast<const RECT *>(lParam);
            SetWindowPos(window, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top,
                         SWP_NOACTIVATE | SWP_NOZORDER);
            tool_chrome::refreshChildFonts(window);
            state->createFixedFont();
            state->layout();
            return 0;
        }
        case WM_PAINT:
            tool_chrome::paintBuffered(
                window, [state](HDC device, const RECT &client) {
                    tool_chrome::paintHeader(
                        state->window, device, client, state->brushes.theme(),
                        workspace_title::shortTitle(
                            workspace_title::Role::LedReplay).data(),
                        108);
                    state->paintView(device, client);
                });
            return 0;
        case WM_DRAWITEM:
            tool_chrome::drawStandardButton(
                reinterpret_cast<const DRAWITEMSTRUCT *>(lParam),
                state->brushes.theme(), IdPin, IdClose);
            return TRUE;
        case WM_TIMER:
            if (wParam == 1) { state->tick(); return 0; }
            if (wParam == 2) { state->pollLoading(); return 0; }
            break;
        case WM_HSCROLL:
            if (reinterpret_cast<HWND>(lParam) == GetDlgItem(window, IdTimeline)) {
                state->seek(); return 0;
            }
            break;
        case WM_LBUTTONDOWN:
            state->selectLamp(static_cast<short>(LOWORD(lParam)),
                              static_cast<short>(HIWORD(lParam)));
            return 0;
        case WM_NOTIFY: {
            auto *notice = reinterpret_cast<NMHDR *>(lParam);
            if (notice->idFrom != IdCommands) break;
            if (notice->code == NM_CUSTOMDRAW) {
                auto *draw = reinterpret_cast<NMLVCUSTOMDRAW *>(lParam);
                if (draw->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
                if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT && state->highlightNoops &&
                    draw->nmcd.dwItemSpec < state->commandPageCount() &&
                    !(ListView_GetItemState(notice->hwndFrom, draw->nmcd.dwItemSpec, LVIS_SELECTED) & LVIS_SELECTED)) {
                    const auto &packet = state->comparison.packets[state->commandRows[state->commandPageStart + draw->nmcd.dwItemSpec]];
                    if (!led_replay::noopLabel(packet).empty()) {
                        draw->clrText = state->brushes.theme().accent;
                        draw->clrTextBk = state->brushes.theme().well;
                    }
                }
                return CDRF_DODEFAULT;
            }
            if (notice->code == LVN_GETDISPINFOW) {
                auto *info = reinterpret_cast<NMLVDISPINFOW *>(lParam);
                const auto index = static_cast<std::size_t>(info->item.iItem);
                if ((info->item.mask & LVIF_TEXT) && index < state->commandPageCount()) {
                    const auto packetIndex = state->commandRows[state->commandPageStart + index];
                    const auto &packet = state->comparison.packets[packetIndex];
                    const auto noop = led_replay::noopLabel(packet);
                    const auto text = std::wstring(packetIndex + 1 == state->playback.cursor() ? L"> " : L"  ") +
                        (noop.empty() ? L"" : L"[" + noop + L"] ") +
                        led_replay::commandSummary(packet, packetIndex);
                    wcsncpy_s(info->item.pszText, info->item.cchTextMax, text.c_str(), _TRUNCATE);
                }
                return 0;
            }
            if (notice->code == LVN_ITEMCHANGED && !state->syncingCommands) {
                auto *change = reinterpret_cast<NMLISTVIEW *>(lParam);
                if ((change->uChanged & LVIF_STATE) && (change->uNewState & LVIS_SELECTED) &&
                    !(change->uOldState & LVIS_SELECTED) && change->iItem >= 0 &&
                    static_cast<std::size_t>(change->iItem) < state->commandPageCount())
                    state->selectCommand(state->commandRows[state->commandPageStart + static_cast<std::size_t>(change->iItem)]);
                return 0;
            }
            break;
        }
        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case IdChoose: state->choose(); return 0;
                case IdAnalyze: state->analyze(); return 0;
                case IdRuntimeA: state->chooseRuntime(false); return 0;
                case IdRuntimeB: state->chooseRuntime(true); return 0;
                case IdFadeTrace: {
                    state->pause();
                    auto path=std::filesystem::path(state->logPath);
                    if (!path.empty()) path.replace_extension(L".fade-trace.json");
                    led_replay::showFadeTrace(window,path.wstring());
                    return 0;
                }
                case IdDisplay: if (HIWORD(wParam) == CBN_SELCHANGE) state->changeDisplay(); return 0;
                case IdReportMode: if (HIWORD(wParam) == CBN_SELCHANGE) state->changeReport(); return 0;
                case IdFilter: if (HIWORD(wParam) == CBN_SELCHANGE) state->changeFilter(); return 0;
                case IdNoopHighlight: if (HIWORD(wParam) == CBN_SELCHANGE) state->changeNoopHighlight(); return 0;
                case IdPreviousPage: state->changeCommandPage(false); return 0;
                case IdNextPage: state->changeCommandPage(true); return 0;
                case IdPlay: state->play(); return 0;
                case IdStep: state->step(); return 0;
                case IdBack: state->back(); return 0;
                case IdDifference: state->nextDifference(); return 0;
                case IdRestart: state->restart(); return 0;
                case IdFinal: state->finalState(); return 0;
                case IdSource: if (HIWORD(wParam) == CBN_SELCHANGE) state->changeSource(); return 0;
                case IdSpeed: if (HIWORD(wParam) == CBN_SELCHANGE) state->changeSpeed(); return 0;
                case IdPin: state->togglePinned(); return 0;
                case IdClose: PostMessageW(window, WM_CLOSE, 0, 0); return 0;
            }
            break;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            return tool_chrome::colorChild(
                message, wParam, lParam, state->brushes.theme(),
                state->brushes.background(), state->brushes.panel());
        case WM_ERASEBKGND: return 1;
        case WM_SYSCOMMAND:
            if ((wParam & 0xFFF0) == tool_chrome::kAlwaysOnTopCommand) {
                state->togglePinned();
                return 0;
            }
            break;
        case WM_CLOSE:
            state->cancelLoading = true;
            state->pause();
            state->savePlacement();
            ShowWindow(window, SW_HIDE);
            return 0;
        case WM_DESTROY:
            state->cancelLoading = true;
            state->window = nullptr;
            return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace detail

Window::Window() : impl_(std::make_unique<Impl>()) {}
Window::~Window() = default;

bool Window::initialize(HINSTANCE instance, const PortablePaths *paths,
                        workbench::Settings *settings,
                        LaunchSettings *launchSettings,
                        RuntimeHost *runtime, std::wstring *error) {
    if (!instance || !paths || !launchSettings || !runtime) {
        if (error) *error = L"LED Replay window initialization is incomplete.";
        return false;
    }
    impl_->instance = instance;
    impl_->paths = paths;
    impl_->settings = settings;
    impl_->launchSettings = launchSettings;
    impl_->runtime = runtime;
    impl_->loadRuntimePreferences();
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = detail::procedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = kiki::native::applicationIcon(instance);
    windowClass.lpszClassName = detail::kClassName;
    if (!RegisterClassExW(&windowClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        if (error) *error = L"Windows could not register the LED Replay window.";
        return false;
    }
    if (error) error->clear();
    return true;
}

void Window::setGame(const std::wstring &tableDirectory, const std::wstring &title,
                     const LaunchSettings &gameSettings) {
    const led_replay::ReplayGame selected{gameSettings.profileId, title, tableDirectory, gameSettings.gamePath};
    const auto &previous = impl_->selectedGame;
    if (previous.tableDirectory == selected.tableDirectory && previous.title == selected.title &&
        previous.profile == selected.profile && previous.gamePath == selected.gamePath) return;
    impl_->selectedGame = selected;
    // A loaded recording owns its context even when the main library changes.
    if (impl_->replayGame.fromLog) return;
    impl_->stopLoading();
    impl_->pause();
    impl_->replayGame = selected;
    // Merely changing a library selection does not need replay artwork.
    // The first replay window creates its presentation on demand.
    if (!impl_->window) return;
    if (impl_->window && !impl_->logPath.empty()) {impl_->analyze(); return;}
    impl_->loadPlayfield();
    if (impl_->window) {
        impl_->runtimeLabels();
        InvalidateRect(impl_->window, nullptr, FALSE);
        impl_->setStatus(L"Choose a recording. Its game identifier selects the replay game automatically.");
    }
}

void Window::ensureWindow() {
    if (!impl_->window) {
        const std::wstring title = workspace_title::taskbarTitle(
            workspace_title::Role::LedReplay, impl_->replayGame.title);
        impl_->window = tool_chrome::createTopLevelWindow(
            impl_->instance, detail::kClassName, title.c_str(), 1040, 760,
            impl_.get(), false);
        if (impl_->window) {
            tool_placement::apply(
                impl_->window, *impl_->paths, detail::kPlacementScope,
                detail::kPlacementKey, detail::kPlacementDefaults, false,
                &impl_->pinPreferenceExplicit);
            tool_chrome::syncAlwaysOnTopMenuItem(impl_->window);
        }
    }
}

void Window::show() {
    ensureWindow();
    if (!impl_->window) return;
    impl_->applyTheme();
    ShowWindow(impl_->window,
               IsIconic(impl_->window) ? SW_RESTORE : SW_SHOW);
    RedrawWindow(impl_->window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN |
                     RDW_UPDATENOW);
    SetForegroundWindow(impl_->window);
}

void Window::browserAction(const std::string &action, HWND pickerOwner) {
    if (!layout_editor::validViewAction(action)) return;
    ensureWindow();
    if (!impl_->window) return;
    if (impl_->loading.valid() && action != "analyze") return;
    // Browser requests arrive through HTTP, so Windows may deny foreground
    // activation. A visible, temporarily topmost owner keeps modal pickers visible.
    const bool picker = action == "open" || action == "runtime-a" || action == "runtime-b";
    const HWND previousForeground = GetForegroundWindow();
    const bool ownedPicker = picker && IsWindow(pickerOwner) && IsWindowVisible(pickerOwner);
    if (ownedPicker) impl_->dialogOwner = pickerOwner;
    if (picker && !ownedPicker) {
        RECT area{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
        if (previousForeground) GetWindowRect(previousForeground, &area);
        impl_->dialogOwner = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
            L"STATIC", L"Gadget - choose replay file", WS_POPUP | WS_CAPTION,
            area.left + (area.right - area.left - 420) / 2,
            area.top + (area.bottom - area.top - 80) / 2, 420, 80,
            nullptr, nullptr, impl_->instance, nullptr);
        if (!impl_->dialogOwner) {
            impl_->setStatus(L"Windows could not open the replay file picker.");
            return;
        }
        ShowWindow(impl_->dialogOwner, SW_SHOW);
        SetForegroundWindow(impl_->dialogOwner);
    }
    const auto split = action.find(':');
    if (split != std::string::npos) {
        const auto name = action.substr(0, split);
        const auto value = std::stoul(action.substr(split + 1));
        const auto combo = [&](int id) { SendMessageW(GetDlgItem(impl_->window, id), CB_SETCURSEL, value, 0); };
        if (name == "seek") {
            SendMessageW(GetDlgItem(impl_->window, detail::IdTimeline), TBM_SETPOS, TRUE, value);
            impl_->seek();
        } else if (name == "record" && value < impl_->comparison.packets.size())
            impl_->selectCommand(value);
        else if (name == "speed") { combo(detail::IdSpeed); impl_->changeSpeed(); }
        else if (name == "display") { combo(detail::IdDisplay); impl_->changeDisplay(); }
        else if (name == "filter") { combo(detail::IdFilter); impl_->changeFilter(); }
        else if (name == "report") { combo(detail::IdReportMode); impl_->changeReport(); }
        else if (name == "noop") { combo(detail::IdNoopHighlight); impl_->changeNoopHighlight(); }
    }
    else if (action == "open") impl_->choose();
    else if (action == "play") impl_->play();
    else if (action == "step") impl_->step();
    else if (action == "back") impl_->back();
    else if (action == "restart") impl_->restart();
    else if (action == "final") impl_->finalState();
    else if (action == "difference") impl_->nextDifference();
    else if (action == "runtime-a") impl_->chooseRuntime(false);
    else if (action == "runtime-b") impl_->chooseRuntime(true);
    else if (action == "analyze") impl_->analyze();
    else if (action == "previous-page") impl_->changeCommandPage(false);
    else if (action == "next-page") impl_->changeCommandPage(true);
    else if (action == "fade") {
        impl_->pause();
        auto path = std::filesystem::path(impl_->logPath);
        if (!path.empty()) path.replace_extension(L".fade-trace.json");
        const HWND trace = led_replay::showFadeTrace(nullptr, path.wstring());
        if (trace) {
            SetWindowPos(trace, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            SetForegroundWindow(trace);
            SetWindowPos(trace, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        }
    }
    if (picker) {
        if (!ownedPicker) DestroyWindow(impl_->dialogOwner);
        impl_->dialogOwner = nullptr;
        if (IsWindow(previousForeground)) SetForegroundWindow(previousForeground);
    }
}

std::string Window::browserState() const {
    using V = json::Value;
    auto number = [](std::uint64_t n) { return V(json::Number{std::to_string(n)}); };
    auto list = [&](bool current) {
        V::Array rows;
        for (const auto &lamp : impl_->lamps(current))
            rows.emplace_back(V::Object{{"id", V(utf8(lamp.id))},
                {"value", number(static_cast<std::uint64_t>(std::max(0.0, lamp.value)))},
                {"active", V(lamp.active)}});
        return V(std::move(rows));
    };
    std::wstring status;
    if (impl_->window) {
        wchar_t text[2048]{};
        GetWindowTextW(GetDlgItem(impl_->window, detail::IdStatus), text, 2048);
        status = text;
    }
    const auto controlText = [&](int id) {
        const HWND control = GetDlgItem(impl_->window, id);
        std::wstring text(GetWindowTextLengthW(control) + 1, L'\0');
        text.resize(GetWindowTextW(control, text.data(), static_cast<int>(text.size())));
        return V(utf8(text));
    };
    const auto selection = [&](int id) {
        return number(impl_->window ? std::max<LRESULT>(0, SendMessageW(GetDlgItem(impl_->window, id), CB_GETCURSEL, 0, 0)) : 0);
    };
    V::Array commands;
    for (std::size_t row = 0; row < impl_->commandPageCount(); ++row) {
        const auto index = impl_->commandRows[impl_->commandPageStart + row];
        const auto &packet = impl_->comparison.packets[index];
        const auto noop = led_replay::noopLabel(packet);
        commands.emplace_back(V::Object{{"row", number(row)}, {"index", number(index)},
            {"text", V(utf8(led_replay::commandSummary(packet, index)))},
            {"noop", V(utf8(noop))}, {"selected", V(index + 1 == impl_->playback.cursor())}});
    }
    return json::encode(V(V::Object{
        {"commands", V(std::move(commands))}, {"report", controlText(detail::IdReport)},
        {"position", controlText(detail::IdCursor)},
        {"display", selection(detail::IdDisplay)}, {"speed", selection(detail::IdSpeed)},
        {"filter", selection(detail::IdFilter)}, {"reportMode", selection(detail::IdReportMode)},
        {"noop", selection(detail::IdNoopHighlight)}, {"loading", V(impl_->loading.valid())},
        {"pageStart", number(impl_->commandPageStart)}, {"visibleRecords", number(impl_->commandRows.size())},
        {"profile", V(utf8(impl_->replayGame.profile))},
        {"status", V(utf8(status))}, {"path", V(utf8(impl_->logPath))},
        {"playing", V(impl_->playing)}, {"offset", number(impl_->playback.offset())},
        {"duration", number(impl_->playback.duration())},
        {"hashA", V(impl_->runtimeTimelines[0].sha256)}, {"hashB", V(impl_->runtimeTimelines[1].sha256)},
        {"runtimeA", V(utf8(impl_->runtimeA))}, {"runtimeB", V(utf8(impl_->runtimeB))},
        {"a", list(false)}, {"b", list(true)}}), 0);
}

bool Window::visible() const {
    return impl_->window && IsWindowVisible(impl_->window);
}

void Window::refresh() {
    if (impl_->window && IsWindowVisible(impl_->window)) impl_->applyTheme();
}

void Window::openLog(const std::wstring &path) {
    if (path.empty()) return;
    ensureWindow();
    if (!impl_->window) return;
    impl_->stopLoading();
    impl_->logPath = path;
    SetWindowTextW(GetDlgItem(impl_->window, detail::IdPath), path.c_str());
    impl_->analyze();
}

void Window::close() {
    impl_->cancelLoading = true;
    impl_->pause();
    if (impl_->window) {
        impl_->savePlacement();
        ShowWindow(impl_->window, SW_HIDE);
    }
}

}  // namespace kiki::native::led_replay_window
