#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "TextEntryDetail.h"
#include "Notice.h"
#include "OwnedDialog.h"
#include "TextInputStyle.h"
#include "DialogButton.h"

#include <cwctype>
#include <utility>
#include <vector>

namespace kiki::native::text_entry {
namespace detail {
namespace {
constexpr wchar_t kWindowClass[] = L"KikiGadgetTextEntryDialog";
using dpi_scaling::pixels;

void measure(HWND owner, Context &context, UINT dpi, const RECT *proposed = nullptr) {
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoW(proposed ? MonitorFromRect(proposed, MONITOR_DEFAULTTONEAREST)
                            : MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor);
    const int available = monitor.rcWork.right - monitor.rcWork.left - pixels(dpi, 32);
    const int width = std::min(pixels(dpi, 520), std::max(pixels(dpi, 320), available));
    HDC dc = GetDC(owner);
    context.layout = detail::measureLayout(dc, dpi, width, context.titleFont, context.bodyFont,
        context.instruction, context.options.detail, context.options.acceptLabel,
        context.options.onLink ? context.options.linkLabel : std::wstring(),
        context.options.multiline ? 196 : 34);
    ReleaseDC(owner, dc);
}

bool create(HWND window, Context &context) {
    tool_chrome::applyFrame(window, context.theme);
    context.header = CreateSolidBrush(context.colors.top);
    context.field = CreateSolidBrush(context.colors.well);
    if (!context.header || !context.field) return false;
    const auto dpi = dpi_scaling::forWindow(window);
    const auto add = [&](const wchar_t *kind, int id, const wchar_t *text, DWORD flags) {
        HWND child = CreateWindowExW(0, kind, text, WS_CHILD | WS_VISIBLE | flags, 0, 0, 0, 0, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        if (!child) return child;
        const auto font = id == kInstruction ? context.titleFont : context.bodyFont;
        SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        context.place(child, dpi);
        if ((flags & BS_TYPEMASK) == BS_OWNERDRAW) owner_draw_button::apply(child);
        return child;
    };
    if (!add(L"STATIC", kInstruction, context.instruction.c_str(), SS_NOPREFIX)) return false;
    const auto &options = context.options;
    if (!options.detail.empty() && !add(L"STATIC", kDetail, options.detail.c_str(), SS_NOPREFIX)) return false;
    HWND edit = add(L"EDIT", kEdit, context.initialValue.c_str(), WS_TABSTOP |
        (options.multiline ? ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN : ES_AUTOHSCROLL) |
        (options.sensitive ? ES_PASSWORD : 0));
    if (!edit) return false;
    if (options.multiline) text_input_style::useSlimScrollBar(edit);
    else text_input_style::apply(edit);
    text_input_style::setTheme(edit, context.theme);
    SendMessageW(edit, EM_SETLIMITTEXT, static_cast<WPARAM>(options.textLimit), 0);
    SendMessageW(edit, EM_SETSEL, 0, options.multiline ? 0 : -1);
    constexpr DWORD action = WS_TABSTOP | BS_OWNERDRAW;
    if (options.onLink && !options.linkLabel.empty() &&
        !add(L"BUTTON", kLink, options.linkLabel.c_str(), action)) return false;
    return add(L"BUTTON", IDCANCEL, L"Cancel", action) &&
           add(L"BUTTON", IDOK, options.acceptLabel.c_str(), action);
}

void accept(HWND window, Context &context) {
    const HWND edit = GetDlgItem(window, kEdit);
    const auto problem = context.readEntry(edit);
    if (!problem.empty()) {
        notice::show(window, problem.c_str(), L"Check the entry", MB_OK | MB_ICONINFORMATION);
        if (IsChild(window, edit)) SetFocus(edit);
        return;
    }
    context.accepted = true;
    DestroyWindow(window);
}

LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto *context = reinterpret_cast<Context *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        context = static_cast<Context *>(reinterpret_cast<const CREATESTRUCTW *>(lParam)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(context));
        return TRUE;
    }
    if (!context) return DefWindowProcW(window, message, wParam, lParam);
    LRESULT frame = 0;
    if (owned_dialog::handleFrame(window, message, wParam, lParam, context->layout.edit.top, &frame))
        return frame;
    switch (message) {
        case WM_CREATE:
            return create(window, *context) ? 0 : -1;
        case WM_SETCURSOR:
            if (context->options.onLink && reinterpret_cast<HWND>(wParam) == GetDlgItem(window, kLink)) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        case WM_DPICHANGED: {
            const UINT dpi = HIWORD(wParam);
            const auto oldTitle = context->titleFont, oldBody = context->bodyFont;
            context->titleFont = ui_style::createPointFont(dpi, ui_style::font::titlePoints, FW_SEMIBOLD);
            context->bodyFont = ui_style::createPointFont(dpi, ui_style::font::detailPoints);
            const auto *suggested = reinterpret_cast<const RECT *>(lParam);
            measure(window, *context, dpi, suggested);
            for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
                const auto font = GetDlgCtrlID(child) == kInstruction ? context->titleFont : context->bodyFont;
                SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
                context->place(child, dpi);
            }
            if (oldTitle) DeleteObject(oldTitle);
            if (oldBody) DeleteObject(oldBody);
            text_input_style::apply(GetDlgItem(window, kEdit));
            SetWindowPos(window, nullptr, suggested->left, suggested->top, context->layout.width,
                         context->layout.height, SWP_NOACTIVATE | SWP_NOZORDER);
            owned_dialog::roundCorners(window, context->layout.width, context->layout.height,
                                       pixels(dpi, ui_style::window::dialogCorner), &context->colors.line);
            RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
            return 0;
        }
        case WM_DRAWITEM: {
            const auto *item = reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
            if (!item || item->CtlType != ODT_BUTTON) break;
            if (item->CtlID == kLink) drawDialogLink(*item, context->buttons(), context->bodyFont);
            else drawDialogButton(*item, context->buttons(), context->bodyFont, item->CtlID == IDOK);
            return TRUE;
        }
        case WM_COMMAND:
            if (LOWORD(wParam) == kLink && context->options.onLink) {
                context->options.onLink();
                return 0;
            }
            if (LOWORD(wParam) == IDOK) {
                accept(window, *context);
                return 0;
            }
            if (LOWORD(wParam) == IDCANCEL) {
                DestroyWindow(window);
                return 0;
            }
            break;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            const int id = GetDlgCtrlID(reinterpret_cast<HWND>(lParam));
            const auto dc = reinterpret_cast<HDC>(wParam);
            SetBkColor(dc, id == kEdit ? context->colors.well : context->colors.top);
            SetTextColor(dc, id == kDetail ? context->colors.muted : context->colors.text);
            return reinterpret_cast<LRESULT>(id == kEdit ? context->field : context->header);
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PRINTCLIENT:
            context->paint(window, reinterpret_cast<HDC>(wParam));
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            context->paint(window, BeginPaint(window, &paint));
            EndPaint(window, &paint);
            return 0;
        }
        case WM_CLOSE:
            DestroyWindow(window);
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}
} // namespace

std::wstring Context::readEntry(HWND edit) {
    std::vector<wchar_t> buffer(static_cast<size_t>(GetWindowTextLengthW(edit)) + 1);
    const int length = GetWindowTextW(edit, buffer.data(), static_cast<int>(buffer.size()));
    int first = 0, last = length;
    while (first < last && std::iswspace(buffer[first])) ++first;
    while (first < last && std::iswspace(buffer[last-1])) --last;
    if (options.sensitive) SecureZeroMemory(result.data(), result.size()*sizeof(wchar_t));
    result.assign(buffer.data()+first, last-first);
    if (options.sensitive) SecureZeroMemory(buffer.data(), buffer.size()*sizeof(wchar_t));
    if (options.problemWith) return options.problemWith(result);
    return result.empty() ? options.emptyValueMessage : std::wstring();
}

HWND Context::open(HWND owner, const std::wstring &title, const DialogTheme &fallback) {
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = procedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return nullptr;

    theme = tool_chrome::rememberedTheme(owner, tool_theme::forDialog(fallback));
    colors = ui_style::surface_style::colors(theme);
    const UINT dpi = dpi_scaling::forWindow(owner);
    titleFont = ui_style::createPointFont(dpi, ui_style::font::titlePoints, FW_SEMIBOLD);
    bodyFont = ui_style::createPointFont(dpi, ui_style::font::detailPoints);
    measure(owner, *this, dpi);
    const auto origin = custom_window_chrome::centeredOverOwner(owner, layout.width, layout.height);
    HWND dialog = CreateWindowExW(owned_dialog::kExtendedStyle, kWindowClass, title.c_str(),
        owned_dialog::kStyle, origin.x, origin.y, layout.width, layout.height, owner, nullptr, instance, this);
    if (dialog) owned_dialog::roundCorners(dialog, layout.width, layout.height,
        pixels(dpi, ui_style::window::dialogCorner), &colors.line);
    return dialog;
}
} // namespace detail

bool show(HWND owner, const std::wstring &windowTitle,
          const std::wstring &instruction, const std::wstring &initialValue,
          std::wstring *value, DialogTheme theme, Options options) {
    if (!owner || !value) return false;
    detail::Context context;
    context.instruction = instruction;
    context.initialValue = initialValue;
    context.options = std::move(options);
    HWND dialog = context.open(owner, windowTitle, theme);
    if (!dialog) return false;
    owned_dialog::runLoop(owner, dialog, GetDlgItem(dialog, detail::kEdit));
    // A quit message can end the modal loop before the window is closed.
    if (IsWindow(dialog)) DestroyWindow(dialog);
    if (!context.accepted) return false;
    *value = std::move(context.result);
    return true;
}

} // namespace kiki::native::text_entry
