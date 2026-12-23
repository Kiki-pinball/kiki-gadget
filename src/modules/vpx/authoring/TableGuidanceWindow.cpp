#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "modules/workspace/shell/DialogChrome.h"
#include "platform/windows/ApplicationIcon.h"
#include "TableGuidanceWindow.h"
#include "platform/windows/WindowRedrawBatch.h"

#include "TableGuidanceCatalog.h"
#include "TableGuidanceStorage.h"
#include "TableGuidanceSync.h"
#include "TableGuidanceDocument.h"
#include "platform/windows/BrowserView.h"
#include "platform/windows/DesktopFileOpen.h"
#include <cstring>
#include <filesystem>
#include "modules/workspace/presentation/WorkspaceWindowTitle.h"
#include "modules/workspace/shell/ThemedListBox.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "modules/workspace/shell/ToolWindowPlacement.h"
#include "platform/windows/dialogs/Notice.h"
#include <algorithm>
#include <array>
#include <memory>

namespace kiki::native::table_authoring {
namespace {
namespace guidance = kiki::gadget::workshop;
constexpr wchar_t kClassName[] = L"KikiTableGuidanceWindow";
const std::wstring kTitle(workspace_title::shortTitle(workspace_title::Role::TableWorkshop));
constexpr wchar_t kPlacementScope[] = L"global", kPlacementKey[] = L"table-authoring";
constexpr tool_placement::Defaults kPlacement{1120, 820, 900, 680};
enum ControlId { IdPin = 7200, IdClose, IdPlaying, IdCreating, IdSearch, IdTopics,
    IdPrompt = IdTopics + 2, IdCode, IdReview, IdText, IdStatus, IdNext,
    IdCopy, IdContribute, IdReport, IdLibrary, IdMinimize, IdMaximize, IdCompat };
constexpr std::array<int, 4> kHeaderControls{IdPin, IdMinimize, IdMaximize, IdClose};
std::wstring displayText(const std::string &text) {
    std::wstring result;
    for (const wchar_t ch : wide(text)) {
        if (ch == L'\n' && (result.empty() || result.back() != L'\r')) result += L'\r';
        result += ch;
    }
    return result;
}
// The optional local converter lives beside this edition's executable.
std::wstring converterPath() {
    std::wstring path(32768, L'\0');
    const DWORD count = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!count || count >= path.size()) return {};
    path.resize(count);
    const auto exe = std::filesystem::path(path).parent_path() / L"kiki-vpx-compat.exe";
    std::error_code error;
    return std::filesystem::is_regular_file(exe, error) ? exe.wstring() : std::wstring{};
}
struct WindowState {
    const std::wstring converter = converterPath();
    HINSTANCE instance = nullptr;
    HWND window = nullptr;
    WindowContext context;
    tool_chrome::ThemeBrushes brushes;
    guidance::Publication publication = guidance::bundledPublication();
    const std::vector<guidance::Guidance> &entries = publication.topics;
    bool playing = true;
    std::shared_ptr<workshop_sync::Result> libraryCheck;
    static constexpr UINT_PTR kLibraryTimer = 7201;
    void loadLibrary() {
        guidance::Publication saved;
        std::wstring error;
        if (workshop_storage::loadPublication(context.paths.dataRoot, &saved, &error) &&
            saved.version > publication.version) publication = std::move(saved);
        playing = std::any_of(entries.begin(), entries.end(), playerTopic);
    }
    static bool playerTopic(const guidance::Guidance &item) {
        return item.category == "Playing with Kiki";
    }
    std::wstring website() const {
        if (!entry()) return {};
        return L"https://kiki-pinball.com/#convert/" + wide(entry()->id) +
            (step == 1 ? L"/code" : sourceView ? L"/source" : L"");
    }
    void refreshLibrary() {
        if (libraryCheck) return;
        libraryCheck=workshop_sync::begin();
        if (libraryCheck) { SetTimer(window,kLibraryTimer,200,nullptr); setStatus(L"Checking for new guides..."); }
    }
    void completeLibraryCheck() {
        if (!libraryCheck || !libraryCheck->done.load(std::memory_order_acquire)) return;
        KillTimer(window,kLibraryTimer);
        const auto result=std::move(libraryCheck);
        if (!result->error.empty()) {
            setStatus(L"Reading offline");
            return;
        }
        std::string detail;
        if (!guidance::canReplace(publication,result->publication,&detail)) { setStatus(wide(detail)); return; }
        if (publication.version==result->publication.version) { setStatus(L"Guides are up to date."); return; }
        std::wstring error;
        if (!workshop_storage::savePublication(context.paths.dataRoot,result->publication,&error)) { setStatus(error); return; }
        const auto selectedId=entry() ? entry()->id : std::string();
        publication = std::move(result->publication);
        selected = -1;
        for (size_t i=0;i<entries.size();++i) if (entries[i].id==selectedId) selected=static_cast<int>(i);
        topics(); showView();
        setStatus(L"Loaded guidance edition "+std::to_wstring(publication.version)+L". Available offline too.");
    }
    browser_view::View browser;
    std::string documentHtml, requestedHtml;
    bool sourceView = false, documentReady = false;
    HFONT codeFont = nullptr;
    ~WindowState() { if (codeFont) DeleteObject(codeFont); }
    std::vector<size_t> matches;
    int selected = 0, step = 0;
    bool loading = false, pinPreferenceExplicit = false;
    const guidance::Guidance *entry() const {
        return selected < 0 ? nullptr : &entries.at(static_cast<size_t>(selected));
    }
    std::string text(int id) const {
        const HWND control = GetDlgItem(window, id);
        const int count = GetWindowTextLengthW(control);
        std::wstring result(static_cast<size_t>(count) + 1, L'\0');
        result.resize(GetWindowTextW(control, result.data(), count + 1));
        return guidance::normalizeText(utf8(result));
    }
    void put(int id, const std::string &value) {
        const bool previous = loading; loading = true;
        SetWindowTextW(GetDlgItem(window, id), displayText(value).c_str());
        loading = previous;
    }
    void setStatus(const std::wstring &value) { SetWindowTextW(GetDlgItem(window, IdStatus), value.c_str()); }
    void topics() {
        const bool previous = loading; loading = true;
        matches = guidance::search(text(IdSearch),entries);
        matches.erase(std::remove_if(matches.begin(), matches.end(), [&](size_t index) {
            return playerTopic(entries[index]) != playing;
        }), matches.end());
        const HWND list = GetDlgItem(window, IdTopics);
        const WindowRedrawBatch redraw(list);
        SendMessageW(list, LB_RESETCONTENT, 0, 0);
        int row = -1;
        for (size_t i = 0; i < matches.size(); ++i) {
            const auto &item = entries[matches[i]];
            const auto title = wide(item.category + " / " + item.title);
            SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(title.c_str()));
            if (static_cast<int>(matches[i]) == selected) row = static_cast<int>(i);
        }
        if (row < 0) { row = matches.empty() ? -1 : 0; selected = row < 0 ? -1 : static_cast<int>(matches[0]); }
        SendMessageW(list, LB_SETCURSEL, row, 0); loading = previous;
    }
    std::string source() const {
        if (!entry()) return {};
        return step == 1 ? guidance::exampleCode(*entry()) : entry()->text;
    }
    bool formattedView() const { return !sourceView; }
    void presentDocument() {
        const bool ready = formattedView() && documentReady && requestedHtml == documentHtml;
        const bool showing = ready && IsWindowVisible(window) && !IsIconic(window);
        // Native fallback and WebView2 are sibling surfaces. Hide the old surface
        // before showing the new one, including asynchronous load completion.
        if (!showing) browser.visible(false);
        ShowWindow(GetDlgItem(window,IdText), ready ? SW_HIDE : SW_SHOW);
        if (showing) browser.visible(true);
    }
    void documentStatus(const std::wstring &status) {
        documentReady = status.empty();
        presentDocument();
        if (!status.empty() && status.find(L"Loading") != 0) setStatus(status + L" View source remains available.");
    }
    void prepareDocument() {
        requestedHtml = documentHtml;
        browser.openDocument(window,context.paths.dataRoot,wide(documentHtml),[this](const std::wstring &status) {
            documentStatus(status);
        },[this](const std::wstring &url) {
            if (FAILED(desktop_file::openUrl(url))) setStatus(L"Windows could not open this reference in your browser.");
        });
    }
    void syncDocument() {
        const bool showing = formattedView() && IsWindowVisible(window) && !IsIconic(window);
        if (showing) prepareDocument();
        RECT bounds{}; GetWindowRect(GetDlgItem(window,IdText),&bounds);
        MapWindowPoints(nullptr,window,reinterpret_cast<POINT *>(&bounds),2);
        browser.resize(bounds,GetDpiForWindow(window));
        presentDocument();
    }
    void refreshSourceFont() {
        const auto normal = reinterpret_cast<HFONT>(SendDlgItemMessageW(window,IdPrompt,WM_GETFONT,0,0));
        SendDlgItemMessageW(window,IdText,WM_SETFONT,reinterpret_cast<WPARAM>(normal),FALSE);
        if (codeFont) { DeleteObject(codeFont); codeFont=nullptr; }
        if (sourceView || step == 1) {
            LOGFONTW font{}; GetObjectW(normal,sizeof(font),&font);
            lstrcpyW(font.lfFaceName,ui_style::font::fixedFace); codeFont=CreateFontIndirectW(&font);
            SendDlgItemMessageW(window,IdText,WM_SETFONT,reinterpret_cast<WPARAM>(codeFont),TRUE);
        }
    }
    void copySource() {
        const auto value = displayText(source());
        if (!OpenClipboard(window)) { setStatus(L"Clipboard unavailable. Try again."); return; }
        bool ok = false;
        const auto bytes = (value.size()+1)*sizeof(wchar_t);
        if (const auto memory = GlobalAlloc(GMEM_MOVEABLE,bytes)) {
            if (auto *target = GlobalLock(memory)) {
                std::memcpy(target,value.c_str(),bytes); GlobalUnlock(memory);
                if (EmptyClipboard()) ok = SetClipboardData(CF_UNICODETEXT,memory) != nullptr;
            }
            if (!ok) GlobalFree(memory);
        }
        CloseClipboard(); setStatus(ok ? L"Source copied without added instructions." : L"Could not copy source.");
    }
    void showView() {
        loading = true;
        browser.visible(false);
        const auto *item = entry();
        const bool hasCode = item && !guidance::exampleCode(*item).empty();
        if (!hasCode) step = 0;
        documentHtml = item ? workshop_document::topic(*item, step == 1, brushes.theme()) :
            workshop_document::html("No matches. Try another search or switch sections.", false, brushes.theme());
        put(IdText, item ? source() : "No matches. Try another search or switch sections.");
        put(IdReview, sourceView ? "Read formatted" : "View source");
        put(IdStatus, "Guidance edition " + std::to_string(publication.version));
        refreshSourceFont();
        for (int id : {IdPlaying,IdCreating,IdSearch,IdTopics,IdPrompt,IdReview,IdCopy,IdLibrary,IdReport,IdContribute,IdNext,IdStatus})
            ShowWindow(GetDlgItem(window,id), SW_SHOW);
        ShowWindow(GetDlgItem(window,IdCode), hasCode ? SW_SHOW : SW_HIDE);
        for (int id : {IdPrompt,IdCode,IdReview,IdCopy,IdLibrary})
            EnableWindow(GetDlgItem(window,id),item != nullptr);
        EnableWindow(GetDlgItem(window,IdNext),item && matches.back() != static_cast<size_t>(selected));
        loading = false; layout(); syncDocument();
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }
    void createControls() {
        const auto add = [&](const wchar_t *kind, const wchar_t *text, DWORD style, int id) {
            return tool_chrome::addChild(window, instance, kind, text, style, id);
        };
        for (const auto &[id, label] : std::initializer_list<std::pair<int, const wchar_t *>>{
            {IdPin,L"Pin window"},{IdMinimize,L"Minimize"},{IdMaximize,L"Maximize"},{IdClose,L"Close"},
            {IdPlaying,L"Playing"},{IdCreating,L"Creating"},{IdPrompt,L"Guide"},{IdCode,L"Code"},
            {IdReview,L"View source"},{IdCopy,L"Copy source"},{IdLibrary,L"Open on website"},
            {IdReport,L"Report an issue"},{IdContribute,L"Contribute"},{IdNext,L"Next topic"}})
            add(L"BUTTON", label, WS_TABSTOP, id);
        if (!converter.empty()) {
            add(L"BUTTON", L"VPX Compatibility", WS_TABSTOP, IdCompat);
            ShowWindow(GetDlgItem(window, IdCompat), SW_SHOW);
        }
        add(L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, IdStatus);
        add(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, IdSearch);
        SendDlgItemMessageW(window, IdSearch, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Search this section"));
        add(L"LISTBOX", L"", WS_TABSTOP | LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT, IdTopics);
        SendDlgItemMessageW(window, IdTopics, LB_SETITEMHEIGHT, 0, tool_chrome::scaled(window, 56));
        add(L"EDIT", L"", WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL | ES_READONLY, IdText);
    }
    void paint(HDC dc, const RECT &client) const {
        const auto &theme = brushes.theme();
        const auto subtitle = playing ? L"Playing with Kiki" : L"Creating with Kiki";
        dialog_chrome::paintHeader(window, dc, client, theme, kTitle, subtitle, 4);
        for (int id : {IdSearch, IdTopics, IdText})
            dialog_chrome::frameField(window, dc, id, theme);
    }
    void layout() {
        RECT client{}; GetClientRect(window, &client);
        const auto px = [&](int logical) { return tool_chrome::scaled(window, logical); };
        const int margin = px(dialog_chrome::inset), gap = px(12), width = client.right - margin * 2;
        const int top = px(dialog_chrome::headerHeight) + gap;
        const int bottom = client.bottom - margin;
        const int action = px(40), content = top + action + gap, actions = bottom - action;
        const auto move = [&](int id, int x, int y, int w, int h) {
            MoveWindow(GetDlgItem(window, id), x, y, std::max(1,w), std::max(1,h), TRUE);
        };
        dialog_chrome::layoutCaption(window, {IdPin, IdMinimize, IdMaximize, IdClose});
        tool_chrome::setTextIfChanged(GetDlgItem(window,IdMaximize),IsZoomed(window) ? L"Restore" : L"Maximize");
        const int side = px(280), x = margin+side+gap, w = width-side-gap;
        const int half = (side-gap)/2;
        move(IdPlaying,margin,top,half,action);
        move(IdCreating,margin+half+gap,top,half,action);
        move(IdSearch,margin,content,side,action);
        const int toolsHeight = converter.empty() ? 0 : action + gap;
        move(IdTopics,margin,content+action+gap,side,actions-content-action-2*gap-toolsHeight);
        if (!converter.empty()) move(IdCompat,margin,actions-toolsHeight,side,action);
        move(IdStatus,margin,actions+px(8),side,px(26));
        move(IdPrompt,x,top,px(92),action);
        move(IdCode,x+px(100),top,px(82),action);
        move(IdReview,x+w-px(296),top,px(152),action);
        move(IdCopy,x+w-px(136),top,px(136),action);
        move(IdText,x,content,w,actions-content-gap);
        const int button = (w-3*gap)/4;
        move(IdLibrary,x,actions,button+px(16),action);
        move(IdReport,x+button+gap+px(16),actions,button+px(8),action);
        move(IdContribute,x+2*(button+gap)+px(24),actions,button-px(12),action);
        move(IdNext,x+3*(button+gap)+px(12),actions,button-px(12),action);
    }
    void savePlacement() { tool_placement::save(window,context.paths,kPlacementScope,kPlacementKey,pinPreferenceExplicit); }
    void togglePinned() { pinPreferenceExplicit=true; tool_chrome::setPinned(window,!tool_chrome::pinned(window)); savePlacement(); InvalidateRect(GetDlgItem(window,IdPin),nullptr,FALSE); }
    void retarget(const WindowContext &next) {
        context = next;
        if (brushes.updateDialog(context.launchpadPalette)) {
            tool_chrome::applyFrame(window,brushes.theme());
            themed_list_box::setTheme(GetDlgItem(window,IdTopics),brushes.theme());
        }
        showView();
    }
};
std::unique_ptr<WindowState> g_window;
LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto *state = reinterpret_cast<WindowState *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        state = static_cast<WindowState *>(reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
        state->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        return TRUE;
    }
    if (!state) return DefWindowProcW(window, message, wParam, lParam);
    switch (message) {
        case WM_CREATE:
            state->brushes.updateDialog(state->context.launchpadPalette);
            tool_chrome::applyFrame(window, state->brushes.theme());
            tool_chrome::addAlwaysOnTopMenuItem(window);
            state->createControls();
            dialog_chrome::watchButtons(window);
            state->loadLibrary();
            state->topics();
            state->showView();
            return 0;
        case WM_NCCALCSIZE: if (wParam) return 0; break;
        case WM_NCHITTEST:
            return tool_chrome::hitTest(window, lParam, kHeaderControls.data(), kHeaderControls.size(), {true, dialog_chrome::headerHeight});
        case WM_GETMINMAXINFO: {
            auto *limits = reinterpret_cast<MINMAXINFO *>(lParam);
            limits->ptMinTrackSize = {tool_chrome::scaled(window, kPlacement.minimumWidth),
                tool_chrome::scaled(window, kPlacement.minimumHeight)};
            MONITORINFO monitor{}; monitor.cbSize = sizeof(monitor);
            if (GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor)) {
                limits->ptMaxPosition = {monitor.rcWork.left-monitor.rcMonitor.left,monitor.rcWork.top-monitor.rcMonitor.top};
                limits->ptMaxSize = {monitor.rcWork.right-monitor.rcWork.left,monitor.rcWork.bottom-monitor.rcWork.top};
            }
            return 0;
        }
        case WM_TIMER: if (wParam == WindowState::kLibraryTimer) { state->completeLibraryCheck(); return 0; } break;
        case WM_SIZE: state->layout(); state->syncDocument(); return 0;
        case WM_SHOWWINDOW: state->syncDocument(); return 0;
        case WM_MOVE: state->browser.moved(); break;
        case WM_DPICHANGED: {
            const auto *bounds = reinterpret_cast<const RECT *>(lParam);
            SetWindowPos(window, nullptr, bounds->left, bounds->top,
                bounds->right - bounds->left, bounds->bottom - bounds->top,
                SWP_NOACTIVATE | SWP_NOZORDER);
            tool_chrome::refreshChildFonts(window);
            state->refreshSourceFont();
            SendDlgItemMessageW(window, IdTopics, LB_SETITEMHEIGHT, 0, tool_chrome::scaled(window, 56));
            state->layout();
            state->syncDocument();
            state->browser.moved();
            RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE | RDW_ALLCHILDREN);
            return 0;
        }
        case WM_PAINT:
            tool_chrome::paintBuffered(window, [state](HDC dc, const RECT &client) {
                state->paint(dc, client);
            });
            return 0;
        case WM_PRINTCLIENT: {
            RECT client{}; GetClientRect(window, &client);
            state->paint(reinterpret_cast<HDC>(wParam), client);
            return 0;
        }
        case WM_DRAWITEM: {
            const auto *item = reinterpret_cast<DRAWITEMSTRUCT *>(lParam);
            if (item->CtlType == ODT_LISTBOX) {
                FillRect(item->hDC, &item->rcItem, state->brushes.panel());
                if (item->itemID != static_cast<UINT>(-1)) {
                    const auto &theme = state->brushes.theme();
                    if (item->itemState & ODS_SELECTED) {
                        ui_style::form::highlight(window, item->hDC, item->rcItem, theme);
                    }
                    std::wstring title(static_cast<size_t>(SendMessageW(item->hwndItem, LB_GETTEXTLEN, item->itemID, 0)) + 1, L'\0');
                    SendMessageW(item->hwndItem, LB_GETTEXT, item->itemID, reinterpret_cast<LPARAM>(title.data()));
                    SetBkMode(item->hDC, TRANSPARENT); SetTextColor(item->hDC, theme.text);
                    RECT bounds = item->rcItem; bounds.left += tool_chrome::scaled(window, 6);
                    bounds.right -= themed_list_box::contentInset(item->hwndItem);
                    const auto separator = title.find(L" / ");
                    const auto category = separator == std::wstring::npos ? L"" : title.substr(0,separator);
                    const auto name = separator == std::wstring::npos ? title : title.substr(separator+3);
                    bounds.left += tool_chrome::scaled(window,8);
                    bounds.right -= tool_chrome::scaled(window,6);
                    LOGFONTW font{};
                    GetObjectW(reinterpret_cast<HFONT>(SendMessageW(item->hwndItem,WM_GETFONT,0,0)),sizeof(font),&font);
                    font.lfHeight=-tool_chrome::scaled(window,11); font.lfWeight=FW_NORMAL;
                    HFONT categoryFont=CreateFontIndirectW(&font);
                    const auto oldFont=SelectObject(item->hDC,categoryFont);
                    RECT categoryBounds=bounds; categoryBounds.top+=tool_chrome::scaled(window,6);
                    SetTextColor(item->hDC,theme.muted);
                    DrawTextW(item->hDC,category.c_str(),-1,&categoryBounds,DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                    font.lfHeight=-tool_chrome::scaled(window,14); font.lfWeight=FW_SEMIBOLD;
                    HFONT titleFont=CreateFontIndirectW(&font); SelectObject(item->hDC,titleFont);
                    bounds.top+=tool_chrome::scaled(window,24);
                    SetTextColor(item->hDC,theme.text);
                    DrawTextW(item->hDC,name.c_str(),-1,&bounds,DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
                    SelectObject(item->hDC,oldFont); DeleteObject(categoryFont); DeleteObject(titleFont);
                    if (owner_draw_button::focusVisible(*item))
                        DrawFocusRect(item->hDC, &bounds);
                }
            } else {
                const int primary = state->playing ? IdPlaying : IdCreating;
                auto themed = *item;
                if (item->CtlID == static_cast<UINT>(IdPrompt + state->step) ||
                    item->CtlID == static_cast<UINT>(state->playing ? IdPlaying : IdCreating))
                    themed.itemState |= ODS_SELECTED;
                dialog_chrome::drawButton(&themed, state->brushes.theme(), {IdPin, IdClose, IdMinimize, primary}, IdMaximize);
            }
            return TRUE;
        }
        case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX:
            return tool_chrome::colorChild(message, wParam, lParam, state->brushes.theme(),
                state->brushes.background(), state->brushes.panel());
        case WM_ERASEBKGND: return 1;
        case WM_COMMAND:
            if (state->loading) return 0;
            switch (LOWORD(wParam)) {
                case IdPlaying: case IdCreating:
                    state->playing = LOWORD(wParam) == IdPlaying;
                    state->step = 0;
                    state->sourceView = false;
                    state->put(IdSearch, "");
                    state->topics();
                    state->showView();
                    return 0;
                case IdReview:
                    state->sourceView = !state->sourceView; state->showView(); return 0;
                case IdCompat:
                    if (FAILED(desktop_file::open(state->converter)))
                        state->setStatus(L"Could not open VPX Compatibility.");
                    return 0;
                case IdCopy: state->copySource(); return 0;
                case IdLibrary: case IdReport: case IdContribute: {
                    const std::wstring url = LOWORD(wParam) == IdLibrary ? state->website() :
                        LOWORD(wParam) == IdReport ? L"https://github.com/Kiki-pinball/kiki/issues/new" :
                        L"https://github.com/Kiki-pinball/kiki/tree/main/guidance";
                    if (!url.empty() && FAILED(desktop_file::openUrl(url)))
                        state->setStatus(L"Could not open the browser.");
                    return 0;
                }
                case IdPrompt: case IdCode:
                    state->sourceView = false;
                    state->step = LOWORD(wParam) - IdPrompt;
                    state->showView();
                    return 0;
                case IdNext: {
                    const auto found = std::find(state->matches.begin(),state->matches.end(),static_cast<size_t>(state->selected));
                    if (found != state->matches.end() && std::next(found) != state->matches.end()) {
                        state->selected = static_cast<int>(*std::next(found));
                        state->step = 0;
                        state->topics();
                        state->showView();
                    }
                    return 0;
                }
                case IdSearch:
                    if (HIWORD(wParam) == EN_CHANGE) { state->topics(); state->step = 0; state->showView(); }
                    return 0;
                case IdTopics:
                    if (HIWORD(wParam) == LBN_SELCHANGE) {
                        const auto row = SendDlgItemMessageW(window, IdTopics, LB_GETCURSEL, 0, 0);
                        state->selected = row < 0 ? -1 : static_cast<int>(state->matches.at(static_cast<size_t>(row)));
                        state->step = 0; state->setStatus(L""); state->showView();
                    }
                    return 0;
                case IdPin: state->togglePinned(); return 0;
                case IdMinimize: ShowWindow(window,SW_MINIMIZE); return 0;
                case IdMaximize: ShowWindow(window,IsZoomed(window) ? SW_RESTORE : SW_MAXIMIZE); return 0;
                case IdClose: case IDCANCEL: SendMessageW(window,WM_CLOSE,0,0); return 0;
            }
            break;
        case WM_SYSCOMMAND:
            if ((wParam & 0xFFF0) == tool_chrome::kAlwaysOnTopCommand) { state->togglePinned(); return 0; }
            break;
        case WM_CLOSE:
            state->savePlacement(); state->browser.visible(false); ShowWindow(window, SW_HIDE); return 0;
        case WM_NCDESTROY:
            KillTimer(window,WindowState::kLibraryTimer); state->browser.close(); SetWindowLongPtrW(window,GWLP_USERDATA,0); state->window=nullptr; return 0;
    }
    return DefWindowProcW(window,message,wParam,lParam);
}
} // namespace

void showWindow(HWND owner, HINSTANCE instance, const WindowContext &context) {
    if (!g_window) {
        WNDCLASSEXW windowClass{};
        windowClass.cbSize = sizeof(windowClass);
        windowClass.lpfnWndProc = procedure;
        windowClass.hInstance = instance;
        windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        windowClass.hIcon = kiki::native::applicationIcon(instance);
        windowClass.lpszClassName = kClassName;
        if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            notice::show(owner, L"Windows could not open Table Guidance.", kTitle.c_str(), MB_OK | MB_ICONERROR);
            return;
        }
        auto state = std::make_unique<WindowState>();
        state->instance = instance;
        state->context = context;
        const HWND window = tool_chrome::createTopLevelWindow(instance, kClassName,
            kTitle.c_str(), kPlacement.width, kPlacement.height, state.get(), false);
        if (!window) {
            notice::show(owner, L"Windows could not open Table Guidance.", kTitle.c_str(), MB_OK | MB_ICONERROR);
            return;
        }
        tool_placement::apply(window, context.paths, kPlacementScope, kPlacementKey,
            kPlacement, false, &state->pinPreferenceExplicit);
        tool_chrome::syncAlwaysOnTopMenuItem(window);
        g_window = std::move(state);
    } else {
        g_window->retarget(context);
    }
    const HWND window = g_window->window;
    ShowWindow(window, IsIconic(window) ? SW_RESTORE : SW_SHOW);
    g_window->syncDocument();
    g_window->refreshLibrary();
    SetForegroundWindow(window);
}

void closeWindow() {
    if (!g_window) return;
    if (g_window->window) {
        g_window->savePlacement();
        DestroyWindow(g_window->window);
    }
    g_window.reset();
}

}  // namespace kiki::native::table_authoring
