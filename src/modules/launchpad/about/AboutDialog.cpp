#include "AboutDialog.h"
#include "platform/windows/style/Style.h"

#include "AboutPainting.h"
#include "ContributorCatalog.h"
#include "core/AsyncSnapshot.h"

#include "platform/windows/BufferedWindowPaint.h"
#include "platform/windows/CustomWindowChrome.h"
#include "platform/windows/dialogs/OwnedDialog.h"

#include <dwmapi.h>
#include <shellapi.h>

#include <cstring>
#include "platform/windows/WicImage.h"
#include "generated/AlbumData.h"

namespace kiki::native::about {
namespace {

constexpr wchar_t kWindowClass[] = L"KikiGadgetAbout";
constexpr int kLicenses = 1002;
constexpr int kAlbum = 1003;
constexpr int kCopyButton = 1001;
constexpr int kRepositoryButton = 1100;
constexpr UINT_PTR kCopiedTimer = 1;
constexpr UINT_PTR kComponentTimer = 2;
constexpr UINT kLoadComponentsMessage = WM_APP + 1;
constexpr wchar_t kCopyLabel[] = L"Copy details";
constexpr wchar_t kCopiedLabel[] = L"Copied";

HFONT createFont(UINT dpi, int points, int weight) {
    return ui_style::createPointFont(dpi, points, weight);
}

struct Context {
    HWND reader = nullptr;
    wic_image::Image album;
    bool showingAlbum = false;
    std::wstring version;
    std::vector<ComponentRow> components;
    Geometry geometry;
    DialogTheme theme;
    PaintFonts fonts;
    InstalledComponents installed;
    kiki::AsyncSnapshot<std::vector<ComponentRow>> componentLoad;
};

/* Close sits at the right edge under the last panel; Copy sits beside it. */
void placeButtons(HWND window, const Geometry &geometry) {
    for (size_t i = 0; i < repositories().size(); ++i)
        MoveWindow(GetDlgItem(window, kRepositoryButton + int(i)),
            scaledPixels(window, 46 + int(i % columns) * 246),
            scaledPixels(window, geometry.repositoriesTop + 44 + int(i / columns) * 32),
            scaledPixels(window, 236), scaledPixels(window, 28), FALSE);
    for (int id : {kLicenses, kAlbum})
        MoveWindow(GetDlgItem(window, id), scaledPixels(window, id == kLicenses ? 28 : 164),
                   scaledPixels(window, geometry.buttonsTop), scaledPixels(window, 120),
                   scaledPixels(window, 40), FALSE);
    MoveWindow(GetDlgItem(window, kCopyButton), scaledPixels(window, 296),
               scaledPixels(window, geometry.buttonsTop),
               scaledPixels(window, 124), scaledPixels(window, 40), FALSE);
    MoveWindow(GetDlgItem(window, IDOK), scaledPixels(window, 432),
               scaledPixels(window, geometry.buttonsTop),
               scaledPixels(window, 124), scaledPixels(window, 40), FALSE);
}

std::wstring licenseText() {
    std::wstring text;
    for (auto [title, key] : {std::pair{L"Kiki Gadget", L"KIKI_COPYING"},
            {L"vpxtool", L"KIKI_VPXTOOL_LICENSE"}, {L"Marked", L"KIKI_MARKED_LICENSE"},
            {L"Highlight.js", L"KIKI_HIGHLIGHT_LICENSE"}}) {
        text += std::wstring(title) + L"\r\n\r\n";
        auto resource = FindResourceW(nullptr, key, MAKEINTRESOURCEW(10));
        auto bytes = resource ? SizeofResource(nullptr, resource) : 0;
        auto data = bytes ? static_cast<const char *>(LockResource(LoadResource(nullptr, resource))) : nullptr;
        if (!data) { text += L"Notice unavailable\r\n"; continue; }
        std::wstring body(bytes, 0);
        body.resize(MultiByteToWideChar(CP_UTF8, 0, data, bytes, body.data(), bytes));
        for (auto ch : body) {
            if (ch == L'\n') text += L'\r';
            if (ch != L'\r') text += ch;
        }
        text += L"\r\n\r\n";
    }
    return text;
}

void placeReader(HWND window, Context &c) {
    MoveWindow(c.reader, scaledPixels(window, 28), scaledPixels(window, 20),
               scaledPixels(window, 524), scaledPixels(window, c.geometry.buttonsTop - 36), TRUE);
    SendMessageW(c.reader, WM_SETFONT, reinterpret_cast<WPARAM>(c.fonts.body), TRUE);
}

void paintAlbum(HWND window, HDC dc, const Context &c) {
    RECT area{};
    GetClientRect(window, &area);
    area.bottom = scaledPixels(window, c.geometry.buttonsTop);
    auto brush = CreateSolidBrush(c.theme.background);
    FillRect(dc, &area, brush);
    DeleteObject(brush);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, c.theme.text);
    SelectObject(dc, c.fonts.title);
    area.top = scaledPixels(window, 12);
    DrawTextW(dc, dedication, -1, &area, DT_CENTER | DT_NOPREFIX);
    const auto &photo = c.album;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = LONG(photo.width);
    info.bmiHeader.biHeight = -LONG(photo.height);
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    const int width = scaledPixels(window, 444);
    const int height = width * photo.height / photo.width;
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    StretchDIBits(dc, (area.right-width)/2, scaledPixels(window, 48), width, height,
                  0, 0, photo.width, photo.height, photo.pixels.data(), &info, DIB_RGB_COLORS, SRCCOPY);
    SelectObject(dc, c.fonts.body);
    area.top = scaledPixels(window, 454);
    DrawTextW(dc, memory, -1, &area, DT_CENTER | DT_NOPREFIX);
}

bool copyToClipboard(HWND window, const std::wstring &text) {
    if (!OpenClipboard(window)) return false;
    bool copied = false;
    if (EmptyClipboard()) {
        const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
        if (HGLOBAL handle = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
            if (void *memory = GlobalLock(handle)) {
                std::memcpy(memory, text.c_str(), bytes);
                GlobalUnlock(handle);
                copied = SetClipboardData(CF_UNICODETEXT, handle) != nullptr;
            }
            if (!copied) GlobalFree(handle);
        }
    }
    CloseClipboard();
    return copied;
}

LRESULT CALLBACK procedure(HWND window, UINT message,
                           WPARAM wParam, LPARAM lParam) {
    auto *context = reinterpret_cast<Context *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        context = static_cast<Context *>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(context));
        return TRUE;
    }
    switch (message) {
        case WM_CREATE: {
            const UINT dpi = GetDpiForWindow(window);
            context->fonts.brand = createFont(dpi, 25, FW_BOLD);
            context->fonts.title = createFont(dpi, kiki::native::ui_style::font::compactTitlePoints, FW_SEMIBOLD);
            context->fonts.body = createFont(dpi, kiki::native::ui_style::font::detailPoints, FW_NORMAL);
            context->fonts.small = createFont(dpi, kiki::native::ui_style::font::controlPoints, FW_NORMAL);
            BOOL dark = TRUE;
            DwmSetWindowAttribute(window, 20, &dark, sizeof(dark));
            for (int id : {kLicenses, kAlbum})
                CreateWindowExW(0, L"BUTTON", id == kLicenses ? L"Licenses" : L"=^.^=",
                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                    window, reinterpret_cast<HMENU>(INT_PTR(id)), GetModuleHandleW(nullptr), nullptr);
            HWND copy = CreateWindowExW(
                0, L"BUTTON", kCopyLabel,
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kCopyButton)),
                GetModuleHandleW(nullptr), nullptr);
            SendMessageW(copy, WM_SETFONT,
                         reinterpret_cast<WPARAM>(context->fonts.body), TRUE);
            EnableWindow(copy, FALSE);
            HWND close = CreateWindowExW(
                0, L"BUTTON", L"Close",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW |
                    BS_DEFPUSHBUTTON,
                0, 0, 0, 0, window,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)),
                GetModuleHandleW(nullptr), nullptr);
            SendMessageW(close, WM_SETFONT,
                         reinterpret_cast<WPARAM>(context->fonts.body), TRUE);
            for (size_t i = 0; i < repositories().size(); ++i) {
                HWND link = CreateWindowExW(0, L"BUTTON", repositories()[i].name.c_str(),
                    WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0,
                    window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kRepositoryButton + i)),
                    GetModuleHandleW(nullptr), nullptr);
                SendMessageW(link, WM_SETFONT, reinterpret_cast<WPARAM>(context->fonts.body), TRUE);
            }
            placeButtons(window, context->geometry);
            // The owned dialog paints once before pumping this message.
            PostMessageW(window, kLoadComponentsMessage, 0, 0);
            SetFocus(close);
            return 0;
        }
        case kLoadComponentsMessage: {
            const auto installed = context->installed;
            const auto version = context->version;
            context->componentLoad.request([installed, version](const auto &cancel) {
                return componentRows(version, installed, &cancel);
            });
            SetTimer(window, kComponentTimer, 100, nullptr);
            return 0;
        }
        case WM_DPICHANGED: {
            const UINT dpi = HIWORD(wParam);
            const auto previous = context->fonts;
            context->fonts.brand = createFont(dpi, 25, FW_BOLD);
            context->fonts.title = createFont(dpi, kiki::native::ui_style::font::compactTitlePoints, FW_SEMIBOLD);
            context->fonts.body = createFont(dpi, kiki::native::ui_style::font::detailPoints, FW_NORMAL);
            context->fonts.small = createFont(dpi, kiki::native::ui_style::font::controlPoints, FW_NORMAL);
            if (context->reader) placeReader(window, *context);
            for (int id = kRepositoryButton; id < kRepositoryButton + int(repositories().size()); ++id)
                SendMessageW(GetDlgItem(window, id), WM_SETFONT, reinterpret_cast<WPARAM>(context->fonts.body), FALSE);
            for (int id : {IDOK, kCopyButton, kAlbum, kLicenses})
                SendMessageW(GetDlgItem(window, id), WM_SETFONT,
                             reinterpret_cast<WPARAM>(context->fonts.body), FALSE);
            for (auto font : {previous.brand, previous.title, previous.body,
                              previous.small})
                if (font) DeleteObject(font);
            placeButtons(window, context->geometry);
            const auto *rect = reinterpret_cast<const RECT *>(lParam);
            SetWindowPos(window, nullptr, rect->left, rect->top,
                         rect->right - rect->left, rect->bottom - rect->top,
                         SWP_NOACTIVATE | SWP_NOZORDER);
            RedrawWindow(window, nullptr, nullptr,
                         RDW_INVALIDATE | RDW_ALLCHILDREN);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            paintBufferedWindow(window, [&](HDC device, const RECT &) {
                if (context->showingAlbum) return paintAlbum(window, device, *context);
                paintDialog(window, device, context->version, context->components,
                            context->geometry, context->theme, context->fonts);
            });
            return 0;
        }
        case WM_DRAWITEM: {
            const auto &draw = *reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
            drawActionButton(draw, context->theme, context->fonts.body,
                             draw.CtlID == IDOK);
            return TRUE;
        }
        case WM_TIMER:
            if (wParam == kComponentTimer) {
                bool finished = false;
                try {
                    if (auto rows = context->componentLoad.take()) {
                        context->components = std::move(*rows);
                        finished = true;
                    }
                } catch (const std::exception &) {
                    for (size_t index : {size_t(1), size_t(2)}) {
                        auto &row = context->components[index];
                        row.value = L"Could not read details";
                        row.detail = row.label + L": " + row.value;
                    }
                    finished = true;
                }
                if (finished) {
                    KillTimer(window, kComponentTimer);
                    EnableWindow(GetDlgItem(window, kCopyButton), TRUE);
                    InvalidateRect(window, nullptr, FALSE);
                }
                return 0;
            }
            if (wParam == kCopiedTimer) {
                KillTimer(window, kCopiedTimer);
                SetWindowTextW(GetDlgItem(window, kCopyButton), kCopyLabel);
                return 0;
            }
            break;
        case WM_COMMAND:
            if (LOWORD(wParam) == kLicenses || LOWORD(wParam) == kAlbum) {
                const bool album = LOWORD(wParam) == kAlbum;
                const bool open = album ? !context->showingAlbum : !IsWindowVisible(context->reader);
                if (album && open && context->album.pixels.empty() &&
                    !wic_image::decode({}, &context->album, albumJpeg, sizeof(albumJpeg))) return 0;
                if (!album && !context->reader) {
                    context->reader = CreateWindowExW(0, L"EDIT", licenseText().c_str(),
                        WS_CHILD | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY,
                        0, 0, 0, 0, window, nullptr, GetModuleHandleW(nullptr), nullptr);
                    if (!context->reader) return 0;
                    placeReader(window, *context);
                }
                context->showingAlbum = album && open;
                if (context->reader) ShowWindow(context->reader, !album && open ? SW_SHOW : SW_HIDE);
                for (size_t i = 0; i < repositories().size(); ++i)
                    ShowWindow(GetDlgItem(window, kRepositoryButton + int(i)), open ? SW_HIDE : SW_SHOW);
                SetDlgItemTextW(window, kAlbum, context->showingAlbum ? L"Back" : L"=^.^=");
                SetDlgItemTextW(window, kLicenses, !album && open ? L"Back" : L"Licenses");
                InvalidateRect(window, nullptr, FALSE);
                return 0;
            }
            if (LOWORD(wParam) >= kRepositoryButton &&
                LOWORD(wParam) < kRepositoryButton + repositories().size()) {
                ShellExecuteW(window, L"open", repositories()[LOWORD(wParam) - kRepositoryButton].url.c_str(),
                              nullptr, nullptr, SW_SHOWNORMAL);
                return 0;
            }
            if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL) {
                DestroyWindow(window);
                return 0;
            }
            if (LOWORD(wParam) == kCopyButton) {
                if (!IsWindowEnabled(GetDlgItem(window, kCopyButton))) return 0;
                if (copyToClipboard(window, clipboardText(context->components))) {
                    SetWindowTextW(GetDlgItem(window, kCopyButton), kCopiedLabel);
                    SetTimer(window, kCopiedTimer, 1600, nullptr);
                }
                return 0;
            }
            break;
        case WM_CLOSE:
            DestroyWindow(window);
            return 0;
        case WM_NCDESTROY:
            if (context) {
                context->componentLoad.stop();
                for (HFONT font : {context->fonts.brand, context->fonts.title,
                                   context->fonts.body, context->fonts.small})
                    if (font) DeleteObject(font);
            }
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace

void show(HWND owner, const std::wstring &version,
          const InstalledComponents &installed, DialogTheme theme) {
    if (!owner) return;
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW cls{};
    cls.cbSize = sizeof(cls);
    cls.style = CS_HREDRAW | CS_VREDRAW;
    cls.lpfnWndProc = procedure;
    cls.hInstance = instance;
    cls.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    cls.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return;

    Context context;
    context.version = version;
    context.components = loadingComponentRows(version, installed);
    context.installed = installed;
    context.geometry = geometryFor(context.components.size());
    context.theme = theme;
    const int width = scaledPixels(owner, 584);
    const int height = scaledPixels(owner, context.geometry.windowHeight);
    const POINT origin =
        custom_window_chrome::centeredOverOwner(owner, width, height);
    HWND dialog = CreateWindowExW(
        WS_EX_DLGMODALFRAME, kWindowClass, L"About Kiki",
        custom_window_chrome::kModalDialogStyle, origin.x, origin.y, width,
        height, owner, nullptr, instance, &context);
    if (!dialog) return;
    owned_dialog::runLoop(owner, dialog, GetDlgItem(dialog, IDOK));
}

}  // namespace kiki::native::about
