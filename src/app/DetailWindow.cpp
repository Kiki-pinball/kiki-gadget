#include "KikiGadgetOperations.h"
#include "platform/windows/style/SpecialtyColors.h"

namespace kiki::gadget_app {
namespace {

/* The selected-table accent is a fixed lime highlight in every palette. */
constexpr COLORREF kSelectionEyebrow = kiki::native::ui_style::card::selectionText;
constexpr COLORREF kSelectionRule = kiki::native::ui_style::card::selectionEdge;

}  // namespace

LRESULT CALLBACK detailProcedure(HWND window, UINT message, WPARAM wParam,
                                 LPARAM lParam) {
    if (message == WM_ERASEBKGND) return 1;
    if (message == WM_SETTEXT) {
        const LRESULT result = DefWindowProcW(window, message, wParam, lParam);
        InvalidateRect(window, nullptr, FALSE);
        return result;
    }
    if (message != WM_PAINT)
        return DefWindowProcW(window, message, wParam, lParam);

    PAINTSTRUCT paint{};
    HDC device = BeginPaint(window, &paint);
    RECT client{};
    GetClientRect(window, &client);
    HDC buffer = CreateCompatibleDC(device);
    HBITMAP bitmap = CreateCompatibleBitmap(
        device, std::max(1L, client.right), std::max(1L, client.bottom));
    HGDIOBJ previousBitmap = bitmap ? SelectObject(buffer, bitmap) : nullptr;
    HDC target = buffer && bitmap ? buffer : device;
    const auto *state = reinterpret_cast<const AppState *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    const kiki::native::tool_theme::Theme theme =
        kiki::native::tool_theme::forPalette(
            state ? state->workbench.launchpadPalette : L"purple");
    const bool contrast = highContrastEnabled();
    HBRUSH backdrop = CreateSolidBrush(contrast ? GetSysColor(COLOR_WINDOW) :
                                                   theme.panel);
    FillRect(target, &client, backdrop);
    DeleteObject(backdrop);
    RECT panel = client;
    InflateRect(&panel, -1, -1);
    HBRUSH fill = CreateSolidBrush(contrast ? GetSysColor(COLOR_WINDOW) :
                                               theme.background);
    HPEN edge = CreatePen(PS_SOLID, 1, contrast ?
        GetSysColor(COLOR_WINDOWTEXT) : theme.edge);
    HGDIOBJ previousBrush = SelectObject(target, fill);
    HGDIOBJ previousPen = SelectObject(target, edge);
    const int radius = dpiPixels(GetDpiForWindow(window), 20);
    RoundRect(target, panel.left, panel.top, panel.right, panel.bottom,
              radius, radius);
    SelectObject(target, previousPen);
    SelectObject(target, previousBrush);
    DeleteObject(edge);
    DeleteObject(fill);
    RECT inner = panel;
    InflateRect(&inner, -dpiPixels(GetDpiForWindow(window), 4),
                -dpiPixels(GetDpiForWindow(window), 4));
    HPEN innerEdge = CreatePen(PS_SOLID, 1, contrast ?
        GetSysColor(COLOR_WINDOWTEXT) : theme.button);
    previousBrush = SelectObject(target, GetStockObject(HOLLOW_BRUSH));
    previousPen = SelectObject(target, innerEdge);
    RoundRect(target, inner.left, inner.top, inner.right, inner.bottom,
              std::max(2, radius - 4), std::max(2, radius - 4));
    SelectObject(target, previousPen);
    SelectObject(target, previousBrush);
    DeleteObject(innerEdge);

    const int length = GetWindowTextLengthW(window);
    std::vector<wchar_t> characters(static_cast<size_t>(length) + 1);
    GetWindowTextW(window, characters.data(), length + 1);
    std::wstring text(characters.data());
    const size_t firstBreak = text.find(L"\r\n");
    const std::wstring headline = firstBreak == std::wstring::npos
        ? text : text.substr(0, firstBreak);
    size_t bodyStart = firstBreak == std::wstring::npos
        ? text.size() : firstBreak + 2;
    while (bodyStart + 1 < text.size() && text[bodyStart] == L'\r' &&
           text[bodyStart + 1] == L'\n')
        bodyStart += 2;
    const std::wstring body = bodyStart < text.size()
        ? text.substr(bodyStart) : L"";
    const int pad = dpiPixels(GetDpiForWindow(window), 22);
    SetBkMode(target, TRANSPARENT);
    RECT eyebrow{pad, pad, client.right - pad,
                 pad + dpiPixels(GetDpiForWindow(window), 20)};
    SelectObject(target, state && state->smallFont ? state->smallFont :
                                                      GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(target, contrast ? GetSysColor(COLOR_WINDOWTEXT) :
                                   kSelectionEyebrow);
    DrawTextW(target, L"SELECTED TABLE", -1, &eyebrow,
              DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
    RECT headlineRect{pad, eyebrow.bottom + dpiPixels(GetDpiForWindow(window), 8),
                      client.right - pad,
                      eyebrow.bottom + dpiPixels(GetDpiForWindow(window), 48)};
    SelectObject(target, state && state->titleFont ? state->titleFont :
                                                      GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(target, contrast ? GetSysColor(COLOR_WINDOWTEXT) :
                                   theme.text);
    DrawTextW(target, headline.c_str(), -1, &headlineRect,
              DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    RECT separator{pad, headlineRect.bottom + dpiPixels(GetDpiForWindow(window), 8),
                   client.right - pad,
                   headlineRect.bottom + dpiPixels(GetDpiForWindow(window), 10)};
    HBRUSH accent = CreateSolidBrush(contrast ? GetSysColor(COLOR_HIGHLIGHT) :
                                                kSelectionRule);
    FillRect(target, &separator, accent);
    DeleteObject(accent);
    RECT bodyRect{pad, separator.bottom + dpiPixels(GetDpiForWindow(window), 14),
                  client.right - pad, client.bottom - pad};
    SelectObject(target, state && state->font ? state->font :
                                                 GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(target, contrast ? GetSysColor(COLOR_WINDOWTEXT) :
                                   theme.muted);
    DrawTextW(target, body.c_str(), -1, &bodyRect,
              DT_LEFT | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);

    if (buffer && bitmap)
        BitBlt(device, 0, 0, client.right, client.bottom, buffer, 0, 0,
               SRCCOPY);
    if (previousBitmap) SelectObject(buffer, previousBitmap);
    if (bitmap) DeleteObject(bitmap);
    if (buffer) DeleteDC(buffer);
    EndPaint(window, &paint);
    return 0;
}

}  // namespace kiki::gadget_app
