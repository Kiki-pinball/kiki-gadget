#include "KikiGadgetOperations.h"
#include "platform/windows/DpiScaling.h"
#include "platform/windows/style/Style.h"
#include "platform/windows/dialogs/OwnedDialog.h"
#include "AddGameSourceChoices.h"

namespace kiki::gadget_app {

void refreshAddGameFonts(HWND window, AddGameSourceContext *context) {
    const auto previous = context->font;
    context->font = kiki::native::ui_style::createPointFont(GetDpiForWindow(window),
        kiki::native::ui_style::font::bodyPoints);
    for(HWND child=GetWindow(window,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))
        SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(context->font),FALSE);
    if (previous) DeleteObject(previous);
}

void createAddGameSourceControls(HWND window,
                                 const AddGameSourceContext *context) {
    add_game_sources::create(window, context->font);
}

LRESULT CALLBACK addGameSourceProcedure(HWND window, UINT message,
                                        WPARAM wParam, LPARAM lParam) {
    auto *context = reinterpret_cast<AddGameSourceContext *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        context = static_cast<AddGameSourceContext *>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(context));
    }
    switch (message) {
        case WM_CREATE:
            refreshAddGameFonts(window,context);
            createAddGameSourceControls(window, context);
            return 0;
        case WM_DPICHANGED: {
            refreshAddGameFonts(window,context);
            add_game_sources::layout(window, HIWORD(wParam));
            const auto *rect=reinterpret_cast<const RECT *>(lParam);
            SetWindowPos(window,nullptr,rect->left,rect->top,rect->right-rect->left,rect->bottom-rect->top,SWP_NOACTIVATE|SWP_NOZORDER);
            kiki::native::owned_dialog::roundCorners(window,rect->right-rect->left,rect->bottom-rect->top,dpiPixels(HIWORD(wParam), kiki::native::ui_style::window::dialogCorner),nullptr);
            RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_NCHITTEST: {
            const LRESULT hit = DefWindowProcW(window, message, wParam, lParam);
            if (hit == HTCLIENT) {
                POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(window, &point);
                if (point.y < dpiPixels(GetDpiForWindow(window), 72))
                    return HTCAPTION;
            }
            return hit;
        }
        case WM_DRAWITEM:
            drawAddGameSourceButton(
                reinterpret_cast<const DRAWITEMSTRUCT *>(lParam), context);
            return TRUE;
        case WM_PAINT:
            paintAddGameSourceWindow(window, context);
            return 0;
        case WM_COMMAND: {
            const int id = LOWORD(wParam);
            if (id == kAddArchive || id == kAddExtraction ||
                id == kAddExistingTable || id == kAddSternDownload || id == kAddSearchVps ||
                id == kAddTableSync || id == IDCANCEL) {
                if (context) context->result = id;
                DestroyWindow(window);
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (context) context->result = IDCANCEL;
            DestroyWindow(window);
            return 0;
        case WM_NCDESTROY:
            if (context && context->font) DeleteObject(context->font);
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace kiki::gadget_app
