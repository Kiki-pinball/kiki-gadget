#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "platform/windows/style/SurfaceStyle.h"
#include "SwitchHistoryWindow.h"
#include "HistoryModel.h"
#include "HistoryPane.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "modules/workspace/shell/ToolWindowPlacement.h"
#include "modules/workspace/presentation/WorkspaceWindowTitle.h"
#include "modules/playtest/ScenarioCatalog.h"
#include <commctrl.h>
#include <array>
#include <filesystem>

namespace kiki::native::switch_history {
namespace {
constexpr wchar_t windowClass[] = L"KikiSwitchHistory";
enum { IdPin = 6950, IdClose, IdNew, IdFollow, IdSave, IdSaveFiltered, IdStatus,
       IdSession, IdMode, IdIds, IdAdd, IdClear, IdAll, IdFiltered, IdAllLabel, IdFilteredLabel, IdSelection };
constexpr int headerIds[] = {IdPin, IdClose};
constexpr tool_placement::Defaults placement{1000, 760, 780, 440, 4};
std::wstring controlText(HWND control) {
    std::wstring text(GetWindowTextLengthW(control) + 1, L'\0');
    text.resize(GetWindowTextW(control, text.data(), static_cast<int>(text.size())));
    return text;
}
}

struct Window::Impl {
    HINSTANCE instance = nullptr;
    HWND window = nullptr;
    const PortablePaths *paths = nullptr;
    workbench::Settings *settings = nullptr;
    advanced_session::Session *session = nullptr;
    std::function<void(const std::wstring &)> saved;
    tool_chrome::ThemeBrushes brushes;
    History history;
    Filter filter;
    HistoryPane all, filtered;
    std::vector<std::size_t> filteredIndices;
    std::size_t indexed = 0, viewing = 0;
    std::wstring tableDirectory, expectedProfile, message, selectedId;
    bool pinExplicit = false;
    ULONGLONG lastPoll = 0;
    ~Impl() { if (window) DestroyWindow(window); }
    int scale(int value) const { return tool_chrome::scaled(window, value); }
    HWND child(int id) const { return GetDlgItem(window, id); }
    Capture *capture() { return viewing < history.captures.size() ? &history.captures[viewing] : nullptr; }
    void status() {
        const auto *current = capture();
        std::wstring text = L"Waiting for VPX attachment or Use ROM. History starts automatically; debug logs are not required.";
        if (current) {
            const auto &recording = current->recording;
            text = (recording.recording && history.connected() ? L"Observing · " : L"Retained capture · ") +
                std::to_wstring(recording.edges.size()) + L" events · " + recording.profile;
            text += L"\r\n" + (recording.problem.empty() ? message : recording.problem);
        }
        tool_chrome::setTextIfChanged(child(IdStatus), text.c_str());
        const bool saveable = current && !current->recording.edges.empty() &&
            current->recording.problem.empty() && !current->directory.empty();
        EnableWindow(child(IdSave), saveable);
        EnableWindow(child(IdSaveFiltered), saveable && !filteredIndices.empty());
        EnableWindow(child(IdAdd), !selectedId.empty());
        tool_chrome::setTextIfChanged(child(IdAllLabel),
            (L"All switches · " + std::to_wstring(current ? current->recording.edges.size() : 0)).c_str());
        tool_chrome::setTextIfChanged(child(IdFilteredLabel),
            (L"Filtered · " + std::to_wstring(filteredIndices.size())).c_str());
    }
    void render(bool reset = false) {
        auto *current = capture();
        if (reset) {
            filteredIndices.clear(); indexed = 0;
            all.selection = filtered.selection = -1;
            selectedId.clear();
            tool_chrome::setTextIfChanged(child(IdSelection), L"Select an event, then Add selected ID. IDs can also be typed, separated by commas.");
        }
        const auto *edges = current ? &current->recording.edges : nullptr;
        if (edges) for (; indexed < edges->size(); ++indexed)
            if (filter.includes((*edges)[indexed])) filteredIndices.push_back(indexed);
        all.edges = filtered.edges = edges;
        filtered.indices = &filteredIndices;
        all.theme = filtered.theme = brushes.theme();
        all.refresh(); filtered.refresh(); status();
    }
    void layout() {
        RECT rect{}; GetClientRect(window, &rect);
        tool_chrome::layoutHeaderIcons(window, rect, IdPin, IdClose);
        const int margin = scale(ui_style::surface_style::tool::margin);
        const int gap = scale(ui_style::space::medium), height = scale(ui_style::field::height);
        const int width = rect.right - 2 * margin;
        MoveWindow(child(IdSession), margin, scale(50), width - scale(288), scale(280), TRUE);
        MoveWindow(child(IdNew), rect.right - margin - scale(280), scale(50), scale(136), height, TRUE);
        MoveWindow(child(IdFollow), rect.right - margin - scale(136), scale(50), scale(136), height, TRUE);
        MoveWindow(child(IdStatus), margin, scale(91), width, scale(48), TRUE);
        MoveWindow(child(IdMode), margin, scale(146), scale(224), scale(180), TRUE);
        MoveWindow(child(IdIds), margin + scale(232), scale(146), width - scale(458), height, TRUE);
        MoveWindow(child(IdAdd), rect.right - margin - scale(218), scale(146), scale(138), height, TRUE);
        MoveWindow(child(IdClear), rect.right - margin - scale(72), scale(146), scale(72), height, TRUE);
        MoveWindow(child(IdSelection), margin, scale(186), width, scale(40), TRUE);
        const int paneWidth = (width - gap) / 2;
        MoveWindow(child(IdAllLabel), margin, scale(231), paneWidth, scale(24), TRUE);
        MoveWindow(child(IdFilteredLabel), margin + paneWidth + gap, scale(231), paneWidth, scale(24), TRUE);
        const int paneHeight = std::max(scale(60), static_cast<int>(rect.bottom) - scale(312));
        MoveWindow(all.window, margin, scale(258), paneWidth, paneHeight, TRUE);
        MoveWindow(filtered.window, margin + paneWidth + gap, scale(258), paneWidth, paneHeight, TRUE);
        MoveWindow(child(IdSave), margin, rect.bottom - margin - height, paneWidth, height, TRUE);
        MoveWindow(child(IdSaveFiltered), margin + paneWidth + gap, rect.bottom - margin - height, paneWidth, height, TRUE);
        render();
    }
    void poll(bool force = false) {
        if (!session) return;
        const auto now = GetTickCount64();
        if (!force && now - lastPoll < 50) return;
        lastPoll = now;
        auto batch = session->switchHistoryAfter(history.cursor());
        const int source = static_cast<int>(session->identity().mode);
        if (batch.available && (!history.connected() || !history.sameSession(batch, source)))
            batch = session->switchHistoryAfter(0);
        const auto count = history.captures.size();
        const auto before = capture() ? capture()->recording.edges.size() : 0;
        const bool matches = !expectedProfile.empty() && _wcsicmp(expectedProfile.c_str(), batch.profile.c_str()) == 0;
        history.observe(batch, source, matches ? tableDirectory : L"", now);
        if (history.captures.size() != count) {
            viewing = history.captures.size() - 1;
            const auto name = L"Capture " + std::to_wstring(viewing + 1) + L" · " + history.captures.back().recording.profile;
            SendMessageW(child(IdSession), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
            SendMessageW(child(IdSession), CB_SETCURSEL, viewing, 0);
            all.follow = filtered.follow = true;
            message = L"Includes the retained background tail (up to 16,384 events). Full observed history stays here until Gadget exits.";
            render(true);
        } else {
            if (matches && !history.captures.empty() && history.captures.back().directory.empty())
                history.captures.back().directory = tableDirectory;
            if (capture() && capture()->recording.edges.size() != before) render();
            else status();
        }
    }
    void newSegment() {
        if (!session) return;
        poll(true);
        auto batch = session->switchHistoryAfter(UINT64_MAX);
        if (!batch.available || !batch.precise) return;
        history.observe({}, 0, L"", GetTickCount64());
        const bool matches = !expectedProfile.empty() && _wcsicmp(expectedProfile.c_str(), batch.profile.c_str()) == 0;
        history.observe(batch, static_cast<int>(session->identity().mode), matches ? tableDirectory : L"", GetTickCount64());
        viewing = history.captures.size() - 1;
        const auto name = L"Capture " + std::to_wstring(viewing + 1) + L" · " + batch.profile;
        SendMessageW(child(IdSession), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
        SendMessageW(child(IdSession), CB_SETCURSEL, viewing, 0);
        all.follow = filtered.follow = true;
        message = L"New segment starts now. Previous captures remain in the list above.";
        render(true);
    }
    void save(bool useFilter) {
        auto *current = capture();
        if (!current || current->directory.empty()) return;
        auto recording = current->recording;
        recording.stop(GetTickCount64());
        if (useFilter) recording = filter.select(recording);
        if (!recording.canSave()) return;
        SYSTEMTIME time{}; GetLocalTime(&time);
        wchar_t stamp[80]{};
        swprintf_s(stamp, L"Switch %s %04u-%02u-%02u %02u-%02u-%02u-%03u",
            useFilter ? L"filtered" : L"recording", time.wYear, time.wMonth, time.wDay,
            time.wHour, time.wMinute, time.wSecond, time.wMilliseconds);
        const auto directory = std::filesystem::path(playtest::directory(current->directory));
        const auto path = directory / (std::wstring(stamp) + L".json");
        std::error_code error; std::filesystem::create_directories(directory, error);
        if (error) message = L"Cannot create the playtest folder: " + wide(error.message());
        else if (playtest::saveValidatedScenarioAtomically(path.wstring(), playtestJson(recording, stamp), &message)) {
            message = L"Saved to this game's Playtests: " + path.filename().wstring();
            if (saved) saved(path.wstring());
        }
        status();
    }
    void changeFilter() {
        filter.whitelist = SendMessageW(child(IdMode), CB_GETCURSEL, 0, 0) == 1;
        filter.parse(controlText(child(IdIds)));
        render(true);
    }
    void hide() {
        poll(true);
        tool_placement::save(window, *paths, L"global", L"switch-history", pinExplicit);
        ShowWindow(window, SW_HIDE);
    }
    static LRESULT CALLBACK procedure(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
        auto *self = reinterpret_cast<Impl *>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<Impl *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
            self->window = window; SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (!self) return DefWindowProcW(window, msg, wp, lp);
        switch (msg) {
            case WM_CREATE: {
                self->brushes.update(self->settings ? self->settings->launchpadPalette : L"purple");
                tool_chrome::applyFrame(window, self->brushes.theme());
                tool_chrome::addAlwaysOnTopMenuItem(window);
                for (const auto &[id, text] : std::array<std::pair<int, const wchar_t *>, 8>{{
                        {IdPin, L"Pin"}, {IdClose, L"Close"}, {IdNew, L"New segment"},
                        {IdFollow, L"Follow live"}, {IdSave, L"Save all as playtest"},
                        {IdSaveFiltered, L"Save filtered as playtest"}, {IdAdd, L"Add selected ID"}, {IdClear, L"Clear"}}})
                    tool_chrome::addChild(window, self->instance, L"BUTTON", text, WS_TABSTOP, id);
                for (int id : {IdStatus, IdAllLabel, IdFilteredLabel, IdSelection})
                    tool_chrome::addChild(window, self->instance, L"STATIC", L"", SS_LEFT, id);
                for (int id : {IdSession, IdMode})
                    tool_chrome::addChild(window, self->instance, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, id);
                for (const auto *name : {L"Hide IDs (blacklist)", L"Only show IDs (whitelist)"})
                    SendMessageW(self->child(IdMode), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name));
                SendMessageW(self->child(IdMode), CB_SETCURSEL, 0, 0);
                tool_chrome::addChild(window, self->instance, L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, IdIds);
                SendMessageW(self->child(IdIds), EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Switch IDs, e.g. C9, C10"));
                self->all.create(window, self->instance, IdAll, L"All switch history");
                self->filtered.create(window, self->instance, IdFiltered, L"Filtered switch history");
                tool_chrome::applyControlFont(self->all.window); tool_chrome::applyControlFont(self->filtered.window);
                self->all.selected = self->filtered.selected = [self](const Edge &edge) {
                    self->selectedId = edge.manualId;
                    const auto label = edge.manualId + L" · " + edge.name + L" · " + (edge.closed ? L"Held" : L"Released");
                    tool_chrome::setTextIfChanged(self->child(IdSelection), label.c_str());
                    self->status();
                };
                self->render(true); self->layout(); SetTimer(window, 1, 50, nullptr); return 0;
            }
            case WM_TIMER: if (IsWindowVisible(window)) self->poll(); return 0;
            case WM_NCCALCSIZE: if (wp) return 0; break;
            case WM_NCHITTEST: return tool_chrome::hitTest(window, lp, headerIds, std::size(headerIds));
            case WM_GETMINMAXINFO: {
                auto *limits = reinterpret_cast<MINMAXINFO *>(lp);
                limits->ptMinTrackSize = {self->scale(placement.minimumWidth), self->scale(placement.minimumHeight)};
                return 0;
            }
            case WM_SIZE: self->layout(); return 0;
            case WM_DPICHANGED: {
                const auto *r = reinterpret_cast<RECT *>(lp);
                SetWindowPos(window, nullptr, r->left, r->top, r->right-r->left, r->bottom-r->top, SWP_NOZORDER | SWP_NOACTIVATE);
                tool_chrome::refreshChildFonts(window); self->layout(); return 0;
            }
            case WM_PAINT:
                tool_chrome::paintBuffered(window, [self](HDC dc, const RECT &r) {
                    tool_chrome::paintHeader(self->window, dc, r, self->brushes.theme(), L"Switch history", 108);
                }); return 0;
            case WM_DRAWITEM: {
                const auto *item = reinterpret_cast<DRAWITEMSTRUCT *>(lp);
                if (item->CtlType == ODT_COMBOBOX) tool_chrome::drawComboItem(item, self->brushes.theme());
                else tool_chrome::drawStandardButton(item, self->brushes.theme(), IdPin, IdClose);
                return TRUE;
            }
            case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX:
                return tool_chrome::colorChild(msg, wp, lp, self->brushes.theme(), self->brushes.background(), self->brushes.panel());
            case WM_ERASEBKGND: return 1;
            case WM_COMMAND:
                switch (LOWORD(wp)) {
                    case IdSession:
                        if (HIWORD(wp) == CBN_SELCHANGE) {
                            self->viewing = SendMessageW(self->child(IdSession), CB_GETCURSEL, 0, 0);
                            self->all.follow = self->filtered.follow = true; self->render(true);
                        } return 0;
                    case IdMode: if (HIWORD(wp) == CBN_SELCHANGE) self->changeFilter(); return 0;
                    case IdIds: if (HIWORD(wp) == EN_CHANGE) self->changeFilter(); return 0;
                    case IdAdd: {
                        auto text = controlText(self->child(IdIds));
                        if (!self->selectedId.empty() && !self->filter.ids.count(Filter::normalized(self->selectedId))) {
                            if (!text.empty()) text += L", ";
                            text += self->selectedId; SetWindowTextW(self->child(IdIds), text.c_str());
                        } return 0;
                    }
                    case IdClear: SetWindowTextW(self->child(IdIds), L""); return 0;
                    case IdNew: self->newSegment(); return 0;
                    case IdFollow: self->all.follow = self->filtered.follow = true; self->render(); return 0;
                    case IdSave: self->save(false); return 0;
                    case IdSaveFiltered: self->save(true); return 0;
                    case IdClose: self->hide(); return 0;
                    case IdPin:
                        self->pinExplicit = true; tool_chrome::setPinned(window, !tool_chrome::pinned(window));
                        InvalidateRect(self->child(IdPin), nullptr, FALSE); return 0;
                } break;
            case WM_SYSCOMMAND:
                if ((wp & 0xFFF0) == tool_chrome::kAlwaysOnTopCommand) return SendMessageW(window, WM_COMMAND, IdPin, 0);
                break;
            case WM_CLOSE: self->hide(); return 0;
            case WM_DESTROY: KillTimer(window, 1); self->window = nullptr; return 0;
        }
        return DefWindowProcW(window, msg, wp, lp);
    }
};

Window::Window() : impl_(std::make_unique<Impl>()) {}
Window::~Window() = default;
void Window::initialize(HINSTANCE instance, const PortablePaths *paths, workbench::Settings *settings,
                        advanced_session::Session *session, std::function<void(const std::wstring &)> saved) {
    impl_->instance = instance; impl_->paths = paths; impl_->settings = settings;
    impl_->session = session; impl_->saved = std::move(saved);
}
bool Window::visible() const { return impl_->window && IsWindowVisible(impl_->window); }
void Window::setGame(const std::wstring &directory, const std::wstring &profile) {
    impl_->tableDirectory = directory; impl_->expectedProfile = profile;
}
void Window::toggle(const std::wstring &directory, const std::wstring &profile) {
    if (visible()) { close(); return; }
    setGame(directory, profile);
    if (!impl_->window) {
        WNDCLASSEXW cls{}; cls.cbSize = sizeof(cls); cls.lpfnWndProc = Impl::procedure;
        cls.hInstance = impl_->instance; cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        cls.hIcon = LoadIconW(impl_->instance, MAKEINTRESOURCEW(101)); cls.lpszClassName = windowClass;
        if (!RegisterClassExW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
        const auto title = workspace_title::taskbarTitle(workspace_title::Role::SwitchHistory, {});
        if (!tool_chrome::createTopLevelWindow(impl_->instance, windowClass, title.c_str(),
                placement.width, placement.height, impl_.get(), false)) return;
        tool_placement::apply(impl_->window, *impl_->paths, L"global", L"switch-history", placement, false, &impl_->pinExplicit);
    }
    ShowWindow(impl_->window, IsIconic(impl_->window) ? SW_RESTORE : SW_SHOW);
    refresh(); SetForegroundWindow(impl_->window);
}
void Window::refresh() {
    if (!visible()) return;
    if (impl_->brushes.update(impl_->settings ? impl_->settings->launchpadPalette : L"purple")) {
        tool_chrome::applyFrame(impl_->window, impl_->brushes.theme());
        impl_->render(); RedrawWindow(impl_->window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
    impl_->poll();
}
void Window::close() { if (impl_->window) impl_->hide(); }

} // namespace kiki::native::switch_history
