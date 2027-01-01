#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "SternSetupWindowDetail.h"

#include <memory>
#include <windowsx.h>
#include "platform/windows/style/FormSurface.h"

namespace kiki::native::stern::detail {
namespace {

thread_local HWND setupWindow = nullptr;

LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto *context = reinterpret_cast<Context *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        context = static_cast<Context *>(reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(context));
        return TRUE;
    }
    if (!context) return DefWindowProcW(window, message, wParam, lParam);

    switch (message) {
    case WM_NCHITTEST: {
        POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ScreenToClient(window, &point);
        return point.y < tool_chrome::scaled(window, kBodyTop) ? HTCAPTION : HTCLIENT;
    }
    case WM_CREATE:
        return initializeControls(window, context) ? 0 : -1;
    case WM_SIZE:
        if (wParam != SIZE_MINIMIZED && GetDlgItem(window, IDOK))
            layoutControls(window, *context);
        return 0;
    case WM_MEASUREITEM: {
        auto *item = reinterpret_cast<MEASUREITEMSTRUCT *>(lParam);
        if (item && item->CtlType == ODT_COMBOBOX && item->CtlID == kReleaseCombo) {
            item->itemHeight = tool_chrome::scaled(window, ui_style::field::rowHeight);
            return TRUE;
        }
        break;
    }
    case WM_DRAWITEM: {
        const auto *item = reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
        if (!item) return FALSE;
        if (item->CtlType == ODT_COMBOBOX && item->CtlID == kReleaseCombo) {
            drawReleaseSearchResult(window, *context, *item);
            return TRUE;
        }
        if (item->CtlType == ODT_STATIC) {
            drawLabel(*context, *item);
            return TRUE;
        }
        if (item->CtlType == ODT_BUTTON) {
            drawAction(*context, *item);
            return TRUE;
        }
        break;
    }
    case WM_CTLCOLORSTATIC: {
        // Selectable paths sit directly on the summary surface, including
        // the native edit's padding and scroll gutter.
        const int id = GetDlgCtrlID(reinterpret_cast<HWND>(lParam));
        if (id == kDestinationPreview || id == kReviewTable || id == kDetected) {
            const auto dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, context->colors.text);
            SetBkColor(dc, context->colors.well);
            SetDCBrushColor(dc, context->colors.well);
            return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
        }
        break;
    }
    case WM_PAINT:
        tool_chrome::paintBuffered(window, [&](HDC dc, const RECT &client) {
            paintWindow(window, *context, dc, client);
        });
        return 0;
    case WM_PRINTCLIENT: {
        RECT client{};
        GetClientRect(window, &client);
        const auto dc = reinterpret_cast<HDC>(wParam);
        paintWindow(window, *context, dc, client);
        // WM_PRINT supplies only the inner text line of a single-line EDIT.
        // Underlay the same nonclient panel that the input adapter paints on screen.
        if (!context->review) {
            RECT field{};
            GetWindowRect(GetDlgItem(window, kFolderName), &field);
            MapWindowPoints(nullptr, window, reinterpret_cast<POINT *>(&field), 2);
            const auto &theme = context->brushes.theme();
            ui_style::drawPanel(dc, field, dpi_scaling::forWindow(window), theme.background,
                theme.panel, theme.edge, tool_chrome::scaled(window, 2 * ui_style::form::corner));
        }
        return 0;
    }
    case DM_GETDEFID: {
        const auto focus = GetFocus();
        if (focus && (focus == GetDlgItem(window, kChangeLocation) ||
                      focus == GetDlgItem(window, kPathFormat) ||
                      focus == GetDlgItem(window, IDCANCEL)))
            return MAKELRESULT(GetDlgCtrlID(focus), DC_HASDEFID);
        return MAKELRESULT(IDOK, DC_HASDEFID);
    }
    case WM_COMMAND:
        if (handleCommand(window, wParam, context)) return 0;
        break;
    case WM_CLOSE:
        DestroyWindow(window);
        return 0;
    case WM_NCDESTROY:
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        // On creation failure the caller still owns the context.
        if (setupWindow == window) {
            setupWindow = nullptr;
            delete context;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
    LRESULT result = 0;
    if (tool_chrome::handleOwnedDialogFrame(window, message, wParam, lParam,
            context->brushes, {0, 0, 0, IDOK}, &result)) {
        if (message == WM_DPICHANGED) applyFieldFont(window, *context);
        return result;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace

HWND createSetupWindow(Context &context) {
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = procedure;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return nullptr;
    return tool_chrome::createOwnedWindow(windowClass.hInstance, context.owner,
        kWindowClass, kTitle, 680, 464, &context, tool_chrome::OwnedWindowKind::Utility);
}

}  // namespace kiki::native::stern::detail

namespace kiki::native::stern {

bool translateTableSetupMessage(MSG *message) {
    const HWND dialog = detail::setupWindow;
    return dialog && message->hwnd && GetAncestor(message->hwnd, GA_ROOT) == dialog &&
           IsDialogMessageW(dialog, message);
}

void showTableSetupWindow(HWND owner, const std::wstring &detectedName,
                          SetupSource source, SetupAccepted accepted,
                          const DestinationOffer *destination) {
    if (!owner || !accepted) return;
    if (HWND existing = detail::setupWindow) {
        if (IsIconic(existing)) ShowWindow(existing, SW_RESTORE);
        SetForegroundWindow(existing);
        return;
    }
    auto pending = std::make_unique<detail::Context>(owner);
    auto &context = *pending;
    context.accepted = std::move(accepted);
    context.detectedName = detectedName;
    context.source = source;
    context.choices = searchReleases(L"");
    if (destination) {
        context.offerDestination = true;
        context.destinationParent = destination->parentDirectory;
        context.landingLeaf = destination->landingLeaf;
        context.imagesParent = destination->imagesParent;
        context.romSet = destination->romSet;
        context.spike2 = destination->spike2;
        context.sourcePath = destination->sourcePath;
        context.chooseTableDirectory = destination->chooseTableDirectory;
        // Keep the system confirmation used by Notice in high-contrast mode.
        HIGHCONTRASTW contrast{sizeof(contrast), 0, nullptr};
        context.nativeConfirmation =
            (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
             (contrast.dwFlags & HCF_HIGHCONTRASTON)) || !ui_style::controlRenderer().ready();
    }
    const Match identified = matchRelease(detectedName);
    if (identified.exact) context.initialSelection = identified.release;
    HWND dialog = detail::createSetupWindow(context);
    if (!dialog) return;
    detail::setupWindow = dialog;
    pending.release(); // WM_NCDESTROY owns cleanup, including owner shutdown.
    const int initialFocus = context.initialSelection && IsWindowEnabled(GetDlgItem(dialog, IDOK))
        ? IDOK : detail::kReleaseCombo;
    ShowWindow(dialog, SW_SHOW);
    SetForegroundWindow(dialog);
    SetFocus(GetDlgItem(dialog, initialFocus));
}

}  // namespace kiki::native::stern
