#include "OptionsWindowDetail.h"
#include "modules/workspace/shell/DialogChrome.h"
#include "platform/windows/style/SpecialtyColors.h"
#include "platform/windows/DpiScaling.h"
#include "modules/diagnostics/ic_player/IcPlayerStore.h"
#include "platform/windows/dialogs/TextInputStyle.h"
#include "platform/windows/dialogs/OwnedDialog.h"

namespace kiki::gadget_app::options {
namespace bindings = kiki::native::bindings;
using kiki::native::options_form::notification;
namespace dialog = native::dialog_chrome;

struct PageTitle {
    const wchar_t *name;
    const wchar_t *description;
};
constexpr PageTitle pages[] = {
    {L"General", L"Choose how Gadget starts and what happens when you minimize or close it."},
    {L"Files & downloads", L"Set your Visual Pinball paths and choose how Gadget handles new tables."},
    {L"Displays", L"Adjust the scale and orientation of a Windows display."},
    {L"Runtime", L"Set game defaults and manage the runtime shared with Visual Pinball."},
    {L"Keybindings", L"Select an action to record a keyboard or controller shortcut."},
    {L"Download accounts", L"Manage the forum accounts you use to download files."},
    {L"VPX settings", L"Review the configuration that applies across Visual Pinball tables."},
    {L"Notifications", L"Manage game notes and the Insider Connected explanation."},
    {L"Shared Library", L"Manage access to files shared with your Google account."},
};
static_assert(std::size(pages) == sharedLibraryPage + 1);
constexpr int railEnd = 216, railLeft = 18, railWidth = railEnd - railLeft - 12;
constexpr int syncGap = 14, footerHeight = 92;


HWND createControl(Context *c, HWND parent, const wchar_t *kind, const wchar_t *text, DWORD style,
                   int id) {
    if (_wcsicmp(kind, L"EDIT") == 0 && (style & ES_MULTILINE))
        style &= ~(WS_VSCROLL | WS_HSCROLL | ES_AUTOHSCROLL);
    HWND child = kiki::native::tool_chrome::addChild(parent, GetModuleHandleW(nullptr), kind, text,
                                                     style, id);
    if (_wcsicmp(kind, L"COMBOBOX") == 0)
        kiki::native::tool_chrome::applyComboTheme(child, c->chromeTheme);
    if (_wcsicmp(kind, L"EDIT") == 0)
        kiki::native::text_input_style::useSlimScrollBar(child);
    kiki::native::text_input_style::setTheme(child, c->chromeTheme);
    kiki::native::tool_chrome::applyCheckBoxTheme(child, c->chromeTheme);
    return child;
}

std::wstring &keyboard(Context *c, size_t row) {
    return row == 0 ? c->state->workbench.loginHotkey
                    : c->state->workbench.inputBindings[row].keyboard;
}

bool conflict(Context *c, size_t row, bool gamepad) {
    const auto &items = c->state->workbench.inputBindings;
    const auto &value = gamepad ? items[row].gamepad : keyboard(c, row);
    for (size_t other = 0; other < items.size(); ++other)
        if (other != row &&
            bindings::conflicts(value, gamepad ? items[other].gamepad : keyboard(c, other)))
            return true;
    return false;
}

void status(Context *c, const std::wstring &text) {
    SetWindowTextW(GetDlgItem(c->window, kHint), text.c_str());
}

void updatePlayerChoice(Context *c) {
    const int row = ListView_GetNextItem(c->rows, -1, LVNI_SELECTED);
    HWND choice = GetDlgItem(c->window, PlayerChoice);
    const bool player = row >= 0 && row < 4;
    ShowWindow(choice, player && c->category == 4 ? SW_SHOW : SW_HIDE);
    ShowWindow(GetDlgItem(c->window, kTestAction), !player && c->category == 4 ? SW_SHOW : SW_HIDE);
    EnableWindow(GetDlgItem(c->window, kPlayer), row >= 0 && row != static_cast<int>(bindings::kInvitePlayers));
    SetWindowTextW(GetDlgItem(c->window, kPlayer), player ? L"Assign player" : L"Configure action...");
    if (!player) {
        SendMessageW(choice, CB_SETCURSEL, -1, 0);
        return;
    }
    const auto &id = c->state->workbench.inputBindings[row].playerId;
    const auto found = std::find(c->playerIds.begin(), c->playerIds.end(), id);
    SendMessageW(choice, CB_SETCURSEL,
                 found == c->playerIds.end() ? -1 : found - c->playerIds.begin(), 0);
}

void refillKeys(Context *c) {
    c->filling = true;
    const int selected = ListView_GetNextItem(c->rows, -1, LVNI_SELECTED);
    SendMessageW(c->rows, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(c->rows);
    while (ListView_DeleteColumn(c->rows, 0)) {
    }
    const wchar_t *titles[] = {L"Action", L"Keyboard", L"Controller", L"IC player / behavior"};
    const int widths[] = {165, 124, 156, 290};
    RECT bounds{};
    GetClientRect(c->rows, &bounds);
    for (int index = 0; index < 4; ++index) {
        LVCOLUMNW col{};
        col.mask = LVCF_TEXT | LVCF_WIDTH;
        col.pszText = const_cast<wchar_t *>(titles[index]);
        col.cx = MulDiv(widths[index], std::max(4L, bounds.right - 4), 735);
        ListView_InsertColumn(c->rows, index, &col);
    }
    kiki::native::ic::PlayerStore players;
    players.load(
        kiki::native::joinPath(c->state->paths.configDirectory, L"insider-connected-players.json"));
    HWND choice = GetDlgItem(c->window, PlayerChoice);
    SendMessageW(choice, CB_RESETCONTENT, 0, 0);
    SendMessageW(
        choice, CB_ADDSTRING, 0,
        reinterpret_cast<LPARAM>(L"Default player or Kiki IC owner for Player Login"));
    c->playerIds = {L""};
    for (const auto &player : players.players()) {
        c->playerIds.push_back(kiki::native::wide(player.text("id")));
        const auto name = kiki::native::wide(kiki::native::ic::identityOf(player).name);
        SendMessageW(choice, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
    }
    for (size_t row = 0; row < bindings::kActionCount; ++row) {
        std::wstring identity = kiki::native::display_action::summary(c->state->workbench.inputBindings[row].display);
        if (row == bindings::kInvitePlayers) identity = L"Kiki IC · invite guests";
        if (row < 4) {
            const auto &id = c->state->workbench.inputBindings[row].playerId;
            const auto *player = players.find(kiki::native::utf8(id));
            identity = id.empty() ? (row == 0 ? L"Default local player or Kiki IC owner" : L"No player assigned")
                       : bindings::isWebsitePlayer(id) ? L"Kiki IC profile (assigned in Insider Connected)"
                       : player   ? kiki::native::wide(kiki::native::ic::identityOf(*player).name)
                                  : L"Player removed";
        }
        std::vector<std::wstring> values{
            bindings::kActionNames[row],
            bindings::label(keyboard(c, row)) + (conflict(c, row, false) ? L" (conflict)" : L""),
            bindings::label(c->state->workbench.inputBindings[row].gamepad) +
                (conflict(c, row, true) ? L" (conflict)" : L""),
            identity};
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = static_cast<int>(row);
        item.pszText = values[0].data();
        ListView_InsertItem(c->rows, &item);
        for (int col = 1; col < 4; ++col)
            ListView_SetItemText(c->rows, row, col, values[col].data());
    }
    ListView_SetItemState(c->rows, std::max(0, selected), LVIS_SELECTED | LVIS_FOCUSED,
                          LVIS_SELECTED | LVIS_FOCUSED);
    SendMessageW(c->rows, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(c->rows, nullptr, FALSE);
    updatePlayerChoice(c);
    c->filling = false;
}

void changeKey(Context *c, int command) {
    const int row = ListView_GetNextItem(c->rows, -1, LVNI_SELECTED);
    if (c->category != 4 || row < 0 || row >= static_cast<int>(bindings::kActionCount))
        return;
    if (row == static_cast<int>(bindings::kInvitePlayers) && (command == kPlayer || command == kTestAction)) {
        if (command == kTestAction) c->state->achievements.invitePlayers();
        return;
    }
    if (row >= 4 && command == kPlayer) {
        configureDisplayBinding(c->state, row, c->window);
        refillKeys(c);
        return;
    }
    if (row >= 4 && command == kTestAction) {
        runDisplayBinding(c->state, row, c->window);
        return;
    }
    auto &s = c->state->workbench;
    const auto previous = s;
    if (command == kKeyboard || command == kGamepad) {
        std::wstring value;
        if (!bindings::capture(c->window, command == kGamepad, &value))
            return;
        (command == kKeyboard ? keyboard(c, row) : s.inputBindings[row].gamepad) = value;
    } else if (command == kClearKeyboard)
        keyboard(c, row).clear();
    else if (command == kClearGamepad)
        s.inputBindings[row].gamepad.clear();
    else if (command == kPlayer && row < 4) {
        const int chosen = SendDlgItemMessageW(c->window, PlayerChoice, CB_GETCURSEL, 0, 0);
        if (chosen < 0 || chosen >= static_cast<int>(c->playerIds.size()))
            return;
        s.inputBindings[row].playerId = c->playerIds[chosen];
    } else
        return;
    std::wstring error;
    if (row < 4) {
        auto binding = s.inputBindings[row];
        binding.keyboard = keyboard(c, row);
        s = previous;
        error = savePlayerKey(c->state, row, binding);
        status(c, error.empty() ? L"Player shortcut saved." : error);
    } else if (!kiki::native::workbench::saveSettings(c->state->paths, s, &error)) {
        s = previous;
        status(c, error);
    } else
        status(c, L"Binding saved. Conflicts are allowed and shown in red.");
    refillKeys(c);
}

void layout(Context *c) {
    RECT b{};
    GetClientRect(c->window, &b);
    const auto px = [&](int n) { return kiki::native::dpi_scaling::pixels(GetDpiForWindow(c->window), n); };
    dialog::layoutCaption(c->window, {kMinimize, kMaximize, kHeaderClose});
    const int top = px(dialog::headerHeight + 4);
    const int left = px(railEnd + 8), width = std::max<int>(px(200), b.right - left - px(12));
    const int bottom = b.bottom - px(footerHeight), height = std::max(px(120), bottom - top);
    // The list box rounds each row separately at fractional display scales.
    const int rows = visiblePageCount() * px(native::ui_style::form::categoryHeight);
    const int listTop = top + px(12);
    MoveWindow(GetDlgItem(c->window, kCategories), px(railLeft), listTop, px(railWidth), rows, TRUE);
    MoveWindow(GetDlgItem(c->window, kTableSync), px(railLeft), listTop + rows + 2 * px(syncGap),
               px(railWidth), px(dialog::actionHeight), TRUE);
    for (auto &form : c->forms)
        if (form) {
            MoveWindow(form->window, left, top, width, height, TRUE);
            form->layout();
        }
    const int start = left + px(12), end = left + width - px(22);
    MoveWindow(c->rows, start, top + px(12), end - start, height - px(132), TRUE);
    int x = start;
    for (auto [id, w] : std::array<std::pair<int, int>, 4>{
             {{kKeyboard, 136}, {kGamepad, 148}, {kClearKeyboard, 116}, {kClearGamepad, 128}}}) {
        MoveWindow(GetDlgItem(c->window, id), x, bottom - px(104), px(w), px(38), TRUE);
        x += px(w + (id == kGamepad ? 24 : 10));
    }
    MoveWindow(GetDlgItem(c->window, PlayerChoice), start, bottom - px(54), end - start - px(212),
               px(250), TRUE);
    MoveWindow(GetDlgItem(c->window, kPlayer), end - px(200), bottom - px(54), px(200), px(38), TRUE);
    MoveWindow(GetDlgItem(c->window, kTestAction), start, bottom - px(54), px(180), px(38), TRUE);
    MoveWindow(GetDlgItem(c->window, kHint), px(dialog::inset), b.bottom - px(64),
               b.right - px(190), px(56), TRUE);
    dialog::layoutActions(c->window, {{kClose, 112}});
    InvalidateRect(c->window, nullptr, FALSE);
}

void selectCategory(Context *c, int category) {
    if (category < 0 || category >= visiblePageCount())
        return;
    c->category = category;
    SendDlgItemMessageW(c->window, kCategories, LB_SETCURSEL, category, 0);
    status(c, L"Choices and switches save immediately. Use Save after editing a text field.");
    createPage(c);
    for (size_t i = 0; i < c->forms.size(); ++i)
        if (c->forms[i])
            ShowWindow(c->forms[i]->window, i == static_cast<size_t>(category) ? SW_SHOW : SW_HIDE);
    for (int id : std::array<int, 8>{kTestAction, kRows, kKeyboard, kGamepad, kClearKeyboard, kClearGamepad,
                                     kPlayer, PlayerChoice})
        ShowWindow(GetDlgItem(c->window, id), category == 4 ? SW_SHOW : SW_HIDE);
    if (c->accounts)
        ShowWindow(c->accounts, category == 5 ? SW_SHOW : SW_HIDE);
    if (c->library)
        ShowWindow(c->library, category == sharedLibraryPage ? SW_SHOW : SW_HIDE);
    if (category == 5) status(c, L"Sign in separately for each forum. Your password is never saved.");
    if (category == sharedLibraryPage) status(c, L"Installed games and local tools are available without signing in.");
    layout(c);
    if (category == 4) {
        refillKeys(c);
        status(c, L"Conflicting bindings are marked in red. Find switch test bindings in Switch Reference.");
    }
    layout(c);
}

LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto *c = reinterpret_cast<Context *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        c = static_cast<Context *>(reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
        c->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(c));
    }
    if (!c)
        return DefWindowProcW(window, message, wParam, lParam);
    if (message == WM_ACTIVATE && LOWORD(wParam) != WA_INACTIVE && c->category == 4 && c->rows) {
        syncVpxPlayers(c->state);
        refillKeys(c);
    }
    if (message == WM_NCCALCSIZE)
        return 0;
    if (message == WM_NCHITTEST) {
        const int icons[] = {kMinimize, kMaximize, kHeaderClose};
        return native::tool_chrome::hitTest(window, lParam, icons, 3, {true, dialog::headerHeight});
    }
    if (message == WM_PAINT) {
        kiki::native::tool_chrome::paintBuffered(window, [&](HDC dc, const RECT &client) {
            const auto &page = pages[c->category];
            dialog::paintHeader(window, dc, client, c->chromeTheme, page.name, page.description, 3);
            const auto px = [window](int n) { return native::dpi_scaling::scaled(window, n); };
            const int bottom = client.bottom - px(footerHeight);
            RECT sync{};
            GetWindowRect(GetDlgItem(window, kTableSync), &sync);
            MapWindowPoints(nullptr, window, reinterpret_cast<POINT *>(&sync), 2);
            const int divider = sync.top - px(syncGap);
            dialog::rule(dc, {sync.left, divider, sync.right, divider + px(1)}, c->chromeTheme);
            dialog::rule(dc, {px(railEnd), px(104), px(railEnd) + px(1), bottom - px(12)}, c->chromeTheme);
            dialog::rule(dc, {px(dialog::inset), bottom, client.right - px(dialog::inset), bottom + px(1)},
                         c->chromeTheme);
        });
        return 0;
    }
    if (message == WM_COMMAND) {
        if (notification(GetDlgItem(window, kHeaderClose), wParam, lParam, BN_CLICKED)) {
            SendMessageW(window, WM_CLOSE, 0, 0);
            return 0;
        }
        if (notification(GetDlgItem(window, kMinimize), wParam, lParam, BN_CLICKED)) {
            ShowWindow(window, SW_MINIMIZE);
            return 0;
        }
        if (notification(GetDlgItem(window, kMaximize), wParam, lParam, BN_CLICKED)) {
            ShowWindow(window, IsZoomed(window) ? SW_RESTORE : SW_MAXIMIZE);
            return 0;
        }
        if (notification(GetDlgItem(window, kTableSync), wParam, lParam, BN_CLICKED)) {
            beginTableFolderSync(c);
            return 0;
        }
        if (notification(GetDlgItem(window, kCategories), wParam, lParam, LBN_SELCHANGE)) {
            selectCategory(
                c, static_cast<int>(SendDlgItemMessageW(window, kCategories, LB_GETCURSEL, 0, 0)));
            return 0;
        }
        if ((LOWORD(wParam) == IDCANCEL && !lParam) ||
            notification(GetDlgItem(window, kClose), wParam, lParam, BN_CLICKED)) {
            SendMessageW(window, WM_CLOSE, 0, 0);
            return 0;
        }
        for (int id : {kKeyboard, kGamepad, kClearKeyboard, kClearGamepad, kPlayer, kTestAction})
            if (notification(GetDlgItem(window, id), wParam, lParam, BN_CLICKED)) {
                changeKey(c, id);
                return 0;
            }
        if (!c->filling)
            pageCommand(c, wParam, lParam);
        return 0;
    }
    if (message == WM_CLOSE) {
        if (!closeDownloadAccountsPanel(c->library) || !closeDownloadAccountsPanel(c->accounts)) {
            status(c, L"Finishing account sign-in cancellation before closing...");
            return 0;
        }
        if (c->state->vpxSetupStatusTarget == GetDlgItem(window, kHint))
            c->state->vpxSetupStatusTarget = nullptr;
        DestroyWindow(window);
        return 0;
    }
    if (message == WM_SIZE && c->rows) {
        kiki::native::tool_chrome::setTextIfChanged(GetDlgItem(window, kMaximize),
                                                    IsZoomed(window) ? L"Restore" : L"Maximize");
        layout(c);
        if (c->category == 4)
            refillKeys(c);
        return 0;
    }
    if (message == WM_GETMINMAXINFO) {
        auto *limits = reinterpret_cast<MINMAXINFO *>(lParam);
        MONITORINFO monitor{};
        monitor.cbSize = sizeof(monitor);
        if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) {
            limits->ptMaxPosition = {monitor.rcWork.left - monitor.rcMonitor.left,
                                     monitor.rcWork.top - monitor.rcMonitor.top};
            limits->ptMaxSize = {monitor.rcWork.right - monitor.rcWork.left,
                                 monitor.rcWork.bottom - monitor.rcWork.top};
        }
        reinterpret_cast<MINMAXINFO *>(lParam)->ptMinTrackSize = {
            kiki::native::dpi_scaling::pixels(GetDpiForWindow(window), 980), kiki::native::dpi_scaling::pixels(GetDpiForWindow(window), 614)};
        return 0;
    }
    if (message == WM_DPICHANGED) {
        const RECT *r = reinterpret_cast<RECT *>(lParam);
        SetWindowPos(window, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        kiki::native::tool_chrome::refreshChildFonts(window);
        SendDlgItemMessageW(window, kCategories, LB_SETITEMHEIGHT, 0,
                            kiki::native::dpi_scaling::pixels(HIWORD(wParam), native::ui_style::form::categoryHeight));
        if (c->category == 4)
            refillKeys(c);
        layout(c);
        return 0;
    }
    if (message == WM_ERASEBKGND) {
        RECT b{};
        GetClientRect(WindowFromDC(reinterpret_cast<HDC>(wParam)), &b);
        FillRect(reinterpret_cast<HDC>(wParam), &b, c->background);
        return 1;
    }
    if (message == WM_CTLCOLORSTATIC || message == WM_CTLCOLORBTN || message == WM_CTLCOLOREDIT ||
        message == WM_CTLCOLORLISTBOX) {
        const bool field = message == WM_CTLCOLOREDIT ||
                           (message == WM_CTLCOLORLISTBOX &&
                            reinterpret_cast<HWND>(lParam) != GetDlgItem(window, kCategories));
        const int id = GetDlgCtrlID(reinterpret_cast<HWND>(lParam));
        SetTextColor(reinterpret_cast<HDC>(wParam),
                     id == kDescription || id == kHint ? c->chromeTheme.muted : c->chromeTheme.text);
        SetBkColor(reinterpret_cast<HDC>(wParam),
                   field ? c->chromeTheme.panel : c->chromeTheme.background);
        return reinterpret_cast<LRESULT>(field ? c->field : c->background);
    }
    if (message == WM_DRAWITEM) {
        auto *d = reinterpret_cast<DRAWITEMSTRUCT *>(lParam);
        if (d->CtlID == kCategories && d->itemID != UINT(-1)) {
            const auto length = SendMessageW(d->hwndItem, LB_GETTEXTLEN, d->itemID, 0);
            if (length == LB_ERR) return TRUE;
            std::wstring label(static_cast<size_t>(length) + 1, L'\0');
            SendMessageW(d->hwndItem, LB_GETTEXT, d->itemID, reinterpret_cast<LPARAM>(label.data()));
            label.resize(length);
            native::ui_style::form::selection(*d, label, c->chromeTheme, true);
            return TRUE;
        }
        if (d->CtlType == ODT_COMBOBOX) {
            kiki::native::tool_chrome::drawComboItem(d, c->chromeTheme);
            return TRUE;
        }
        if (d->CtlType == ODT_STATIC && d->CtlID == kSection) {
            dialog::heading(*d, c->chromeTheme);
            return TRUE;
        }
        if (d->CtlType == ODT_BUTTON) {
            const int id = static_cast<int>(d->CtlID);
            const bool primary = id == kPlayer || id == VpxIniSave || id == RuntimeTextSave;
            dialog::drawButton(d, c->chromeTheme, {0, kHeaderClose, kMinimize, primary ? id : 0}, kMaximize);
            return TRUE;
        }
    }
    if (message == WM_NOTIFY) {
        auto *n = reinterpret_cast<NMHDR *>(lParam);
        if (n->hwndFrom == c->rows && n->code == LVN_ITEMCHANGED && !c->filling)
            updatePlayerChoice(c);
        if (n->hwndFrom == c->rows && n->code == NM_DBLCLK) {
            const auto *click = reinterpret_cast<NMITEMACTIVATE *>(lParam);
            changeKey(c, click->iSubItem == 3 ? kPlayer : kKeyboard);
            return 0;
        }
        if (n->hwndFrom == c->rows && n->code == NM_CUSTOMDRAW) {
            auto *d = reinterpret_cast<NMLVCUSTOMDRAW *>(lParam);
            if (d->nmcd.dwDrawStage == CDDS_PREPAINT)
                return CDRF_NOTIFYITEMDRAW;
            if (d->nmcd.dwDrawStage == CDDS_ITEMPREPAINT)
                return CDRF_NOTIFYSUBITEMDRAW;
            if (d->nmcd.dwDrawStage == (CDDS_ITEMPREPAINT | CDDS_SUBITEM)) {
                d->clrText = c->chromeTheme.text;
                if (d->nmcd.dwItemSpec < bindings::kActionCount &&
                    (d->iSubItem == 1 || d->iSubItem == 2) &&
                    conflict(c, d->nmcd.dwItemSpec, d->iSubItem == 2))
                    d->clrText = kiki::native::ui_style::color::danger;
                return CDRF_NEWFONT;
            }
        }
    }
    return DefWindowProcW(window, message, wParam, lParam);
}
} // namespace kiki::gadget_app::options

namespace kiki::gadget_app {
void showOptions(AppState *state, bool keybindings) {
    using namespace options;
    Context c;
    c.state = state;
    c.chromeTheme = dialog::style::dialog::theme(native::tool_theme::forPalette(state->workbench.launchpadPalette));
    c.background = CreateSolidBrush(c.chromeTheme.background);
    c.field = CreateSolidBrush(c.chromeTheme.panel);
    WNDCLASSW cls{};
    cls.lpfnWndProc = options::procedure;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.lpszClassName = L"KikiCentralOptions";
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&cls);
    RECT owner{};
    GetWindowRect(state->window, &owner);
    const UINT dpi = GetDpiForWindow(state->window);
    HWND window = CreateWindowExW(WS_EX_CONTROLPARENT, cls.lpszClassName, L"Options",
                                  kiki::native::custom_window_chrome::kResizableWindowStyle,
                                  owner.left + 24, owner.top + 24, kiki::native::dpi_scaling::pixels(dpi, 1100),
                                  kiki::native::dpi_scaling::pixels(dpi, 730), state->window, nullptr, cls.hInstance, &c);
    if (!window) {
        DeleteObject(c.background);
        DeleteObject(c.field);
        return;
    }
    kiki::native::tool_chrome::applyFrame(window, c.chromeTheme);
    const auto add = [&](const wchar_t *kind, const wchar_t *text, DWORD style, int id) {
        HWND child = createControl(&c, window, kind, text, style, id);
        return child;
    };
    add(L"BUTTON", L"Close", BS_OWNERDRAW, kHeaderClose);
    add(L"BUTTON", L"Minimize", BS_OWNERDRAW, kMinimize);
    add(L"BUTTON", L"Maximize", BS_OWNERDRAW, kMaximize);
    HWND categories =
        add(L"LISTBOX", L"", WS_TABSTOP | LBS_NOTIFY | LBS_HASSTRINGS | LBS_OWNERDRAWFIXED,
            kCategories);
    SendMessageW(categories, LB_SETITEMHEIGHT, 0, kiki::native::dpi_scaling::pixels(dpi, native::ui_style::form::categoryHeight));
    for (int page = 0; page < visiblePageCount(); ++page)
        SendMessageW(categories, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(pages[page].name));
    add(L"BUTTON", tableSyncTitle, WS_TABSTOP | BS_OWNERDRAW, kTableSync);
    c.rows =
        add(WC_LISTVIEWW, L"", WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS, kRows);
    ListView_SetExtendedListViewStyle(c.rows, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    ListView_SetBkColor(c.rows, c.chromeTheme.panel);
    ListView_SetTextBkColor(c.rows, c.chromeTheme.panel);
    ListView_SetTextColor(c.rows, c.chromeTheme.text);
    kiki::native::tool_chrome::applyListTheme(c.rows, c.chromeTheme);
    add(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, kHint);
    for (auto [id, text] :
         std::array<std::pair<int, const wchar_t *>, 7>{{{kKeyboard, L"Record key..."},
                                                         {kGamepad, L"Record button..."},
                                                         {kClearKeyboard, L"Clear key"},
                                                         {kClearGamepad, L"Clear button"},
                                                         {kPlayer, L"Assign player"},
                                                         {kTestAction, L"Test action"},
                                                         {kClose, L"Close"}}})
        add(L"BUTTON", text, WS_TABSTOP | BS_OWNERDRAW, id);
    add(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, PlayerChoice);
    dialog::watchButtons(window);
    selectCategory(&c, keybindings ? 4 : 0);
    kiki::native::owned_dialog::runLoop(state->window, window, categories);
    if (IsWindow(window))
        DestroyWindow(window);
    if (state->vpxSetupStatusTarget == GetDlgItem(window, kHint) ||
        !IsWindow(state->vpxSetupStatusTarget))
        state->vpxSetupStatusTarget = nullptr;
    if (c.refreshLibrary)
        PostMessageW(state->window, WM_COMMAND, IdSimpleRefresh, 0);
    DeleteObject(c.field);
    DeleteObject(c.background);
}
} // namespace kiki::gadget_app
