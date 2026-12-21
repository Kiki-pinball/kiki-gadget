#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "TopperManagerDialogDetail.h"
#include "platform/windows/style/Style.h"

#include "platform/windows/dialogs/OwnedDialog.h"

namespace kiki::native::backglass::topper_manager {
namespace {

using namespace detail;

HFONT semiboldOf(HWND control) {
    HFONT base = reinterpret_cast<HFONT>(
        SendMessageW(control, WM_GETFONT, 0, 0));
    LOGFONTW description{};
    if (!base || !GetObjectW(base, sizeof(description), &description))
        return nullptr;
    description.lfWeight = FW_SEMIBOLD;
    return CreateFontIndirectW(&description);
}

void createControls(DialogState &state) {
    HWND window = state.window;
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    RECT client{};
    GetClientRect(window, &client);
    const auto px = [window](int logical) {
        return tool_chrome::scaled(window, logical);
    };
    const int margin = px(tool_chrome::kHeaderMargin);
    const int gap = px(tool_chrome::kHeaderGap);
    const int buttonHeight = px(38);
    const int lineHeight = px(22);
    const int footerTop = client.bottom - margin - buttonHeight;
    const int noteTop = footerTop - gap - lineHeight;
    const int listTop = tool_chrome::headerHeight(window) + margin;

    HWND list = tool_chrome::addChild(
        window, instance, L"LISTBOX", L"",
        LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS |
            LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP, IdList);
    SendMessageW(list, LB_SETITEMHEIGHT, 0, px(kRowHeight));
    MoveWindow(list, margin, listTop, client.right - 2 * margin,
               noteTop - gap - listTop, TRUE);
    tool_chrome::roundChildWindow(list, kiki::native::ui_style::field::corner);
    state.titleFont = semiboldOf(list);
    HWND note = tool_chrome::addChild(window, instance, L"STATIC", L"",
                                      SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS,
                                      IdNote);
    MoveWindow(note, margin, noteTop, client.right - 2 * margin, lineHeight,
               TRUE);
    struct Action { int id; const wchar_t *label; int width; };
    const Action actions[] = {
        {IdUse, L"Show this topper", 160},
        {IdAddFile, L"Install a video file...", 180},
        {IdShowFolder, L"Show in folder", 140},
        {IdDelete, L"Remove", 100},
    };
    int actionX = margin;
    for (const Action &action : actions) {
        HWND button = tool_chrome::addChild(window, instance, L"BUTTON",
                                            action.label,
                                            BS_PUSHBUTTON | WS_TABSTOP,
                                            action.id);
        MoveWindow(button, actionX, footerTop, px(action.width), buttonHeight,
                   TRUE);
        actionX += px(action.width) + gap;
    }
    HWND close = tool_chrome::addChild(window, instance, L"BUTTON", L"Close",
                                       BS_PUSHBUTTON | WS_TABSTOP,
                                       IdCloseButton);
    MoveWindow(close, client.right - margin - px(90), footerTop, px(90),
               buttonHeight, TRUE);
}

LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wParam,
                           LPARAM lParam) {
    auto *state = reinterpret_cast<DialogState *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *creation = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        state = reinterpret_cast<DialogState *>(creation->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(state));
        state->window = window;
        return TRUE;
    }
    if (!state) return DefWindowProcW(window, message, wParam, lParam);
    if (message == WM_DRAWITEM) {
        const auto *item = reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
        if (item->CtlID == IdList) {
            drawRow(*state, item);
            return TRUE;
        }
        if (item->CtlID == IdDelete) {
            const tool_theme::ButtonColors colors =
                (item->itemState & ODS_DISABLED)
                    ? tool_theme::disabledButton()
                    : tool_theme::removeButton(
                          (item->itemState & ODS_SELECTED) != 0);
            tool_chrome::drawButton(item, state->brushes.theme(), colors,
                                    tool_chrome::Glyph::Label, false);
            return TRUE;
        }
    }
    LRESULT result = 0;
    if (tool_chrome::handleOwnedDialogFrame(
            window, message, wParam, lParam, state->brushes,
            tool_chrome::HeaderButtons{0, 0, 0, IdUse}, &result))
        return result;
    switch (message) {
        case WM_CREATE:
            state->brushes.update(state->context.palette);
            tool_chrome::applyFrame(window, state->brushes.theme());
            createControls(*state);
            refreshList(*state);
            return 0;
        case WM_PAINT:
            tool_chrome::paintBuffered(
                window, [window, state](HDC device, const RECT &client) {
                    const std::wstring title =
                        L"Toppers · " + (state->context.gameLabel.empty()
                                             ? L"Selected game"
                                             : state->context.gameLabel);
                    tool_chrome::paintHeader(window, device, client,
                                             state->brushes.theme(),
                                             title.c_str(), 28);
                });
            return 0;
        case WM_COMMAND:
            if (LOWORD(wParam) == IdList) {
                if (HIWORD(wParam) == LBN_SELCHANGE) {
                    refreshList(*state);
                    InvalidateRect(GetDlgItem(window, IdList), nullptr,
                                   FALSE);
                }
                if (HIWORD(wParam) == LBN_DBLCLK) useSelected(*state);
                return 0;
            }
            switch (LOWORD(wParam)) {
                case IdUse: useSelected(*state); return 0;
                case IdAddFile: addFile(*state); return 0;
                case IdShowFolder: showInFolder(*state); return 0;
                case IdDelete: deleteSelected(*state); return 0;
                case IdCloseButton: DestroyWindow(window); return 0;
            }
            break;
        case WM_CLOSE:
            DestroyWindow(window);
            return 0;
        case WM_DESTROY:
            if (state->titleFont) DeleteObject(state->titleFont);
            state->titleFont = nullptr;
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            state->window = nullptr;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace

DialogResult show(HWND owner, HINSTANCE instance,
                  const DialogContext &context) {
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = procedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    if (!RegisterClassExW(&windowClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return {};
    DialogState state;
    state.context = context;
    HWND dialog = tool_chrome::createOwnedWindow(
        instance, owner, kClassName, L"Manage toppers", kWidth, kHeight,
        &state, tool_chrome::OwnedWindowKind::Dialog);
    if (!dialog) return {};
    owned_dialog::runLoop(owner, dialog, GetDlgItem(dialog, IdList));
    return state.result;
}

}  // namespace kiki::native::backglass::topper_manager
