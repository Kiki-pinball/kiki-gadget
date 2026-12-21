#include "KikiGadgetOperations.h"
#include "GalleryStatusTooltips.h"
#include "GallerySizing.h"
#include "modules/launchpad/dashboard/GameSearch.h"

namespace kiki::gadget_app {

RECT galleryViewport(HWND window) {
    RECT client{};
    GetClientRect(window, &client);
    client.top = std::min(client.bottom, static_cast<LONG>(dpiPixels(GetDpiForWindow(window), 56)));
    return client;
}

void refreshGalleryFilter(HWND window) {
    auto *view = galleryView(window);
    auto *state = reinterpret_cast<AppState *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!view || !state) return;
    view->visible.clear();

    for (size_t index = 0; index < state->tables.size(); ++index) {
        if (kiki::launchpad::dashboard::matchesGameSearch(dashboardDisplayName(state, index), view->query) ||
            kiki::launchpad::dashboard::matchesGameSearch(state->tables[index].title, view->query))
            view->visible.push_back(static_cast<int>(index));
    }
}

kiki::launchpad::dashboard::SquareCardGrid galleryGrid(HWND window) {
    RECT client = galleryViewport(window);
    auto *state = reinterpret_cast<AppState *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    const int preferred = state ? state->workbench.galleryCardSize : 0;
    const UINT dpi = GetDpiForWindow(window);
    auto grid = kiki::launchpad::dashboard::calculatePreferredSquareCardGrid(
        static_cast<int>(client.right) - (preferred ? dpiPixels(dpi, 24) : 0),
        static_cast<int>(client.bottom - client.top), galleryView(window) ? static_cast<int>(galleryView(window)->visible.size()) : 0,
        dpiPixels(dpi, 18), dpiPixels(dpi, preferred));
    return grid;
}

int galleryColumns(HWND window) {
    return galleryGrid(window).columns;
}

RECT galleryCardRect(HWND window, int index) {
    const auto *view = galleryView(window);
    if (!view) return RECT{};
    const auto found = std::find(view->visible.begin(), view->visible.end(), index);
    if (found == view->visible.end()) return RECT{};
    const auto card = kiki::launchpad::dashboard::squareCardRectangle(
        galleryGrid(window), static_cast<int>(found - view->visible.begin()));
    const int offset = view->scrollbar.position - galleryViewport(window).top;
    return RECT{card.left, card.top - offset, card.right, card.bottom - offset};
}

void rebuildGalleryConfigurationTooltips(HWND gallery) {
    HWND tooltip = reinterpret_cast<HWND>(
        GetWindowLongPtrW(gallery, sizeof(LONG_PTR) * 2));
    if (!tooltip) return;
    const size_t previousCount = static_cast<size_t>(
        GetWindowLongPtrW(gallery, sizeof(LONG_PTR) * 3));
    for (size_t index = 0; index < previousCount; ++index) {
        gallery_status_tooltips::remove(tooltip, gallery, index, true);
        gallery_status_tooltips::remove(tooltip, gallery, index, false);
        TOOLINFOW tool{};
        tool.cbSize = sizeof(tool);
        tool.hwnd = gallery;
        tool.uId = index + 1;
        SendMessageW(tooltip, TTM_DELTOOLW, 0,
                     reinterpret_cast<LPARAM>(&tool));
    }
    auto *state = reinterpret_cast<AppState *>(
        GetWindowLongPtrW(gallery, GWLP_USERDATA));
    if (!state) return;
    RECT client = galleryViewport(gallery);
    for (size_t index = 0; index < state->tables.size(); ++index) {
        gallery_status_tooltips::remove(tooltip, gallery, index, true);
        gallery_status_tooltips::remove(tooltip, gallery, index, false);
        if (!state->tables[index].standaloneExtractedRoot) continue;
        const RECT card = galleryCardRect(gallery, static_cast<int>(index));
        RECT corner{std::max(card.left, card.right -
                                      dpiPixels(GetDpiForWindow(gallery), 52)),
                    card.top, card.right,
                    std::min(card.bottom, card.top +
                                           dpiPixels(GetDpiForWindow(gallery), 52))};
        RECT visible{};
        IntersectRect(&visible, &corner, &client);
        TOOLINFOW tool{};
        tool.cbSize = sizeof(tool);
        tool.uFlags = TTF_SUBCLASS;
        tool.hwnd = gallery;
        tool.uId = index + 1;
        tool.rect = visible;
        tool.lpszText = const_cast<wchar_t *>(
            L"Not configured to be used with VPX yet");
        SendMessageW(tooltip, TTM_ADDTOOLW, 0,
                     reinterpret_cast<LPARAM>(&tool));
    }
    SetWindowLongPtrW(gallery, sizeof(LONG_PTR) * 3,
                      static_cast<LONG_PTR>(state->tables.size()));
}

void repositionGalleryConfigurationTooltips(HWND gallery) {
    HWND tooltip = reinterpret_cast<HWND>(
        GetWindowLongPtrW(gallery, sizeof(LONG_PTR) * 2));
    auto *state = reinterpret_cast<AppState *>(
        GetWindowLongPtrW(gallery, GWLP_USERDATA));
    if (!tooltip || !state) return;
    RECT client = galleryViewport(gallery);
    for (size_t index = 0; index < state->tables.size(); ++index) {
        gallery_status_tooltips::remove(tooltip, gallery, index, true);
        gallery_status_tooltips::remove(tooltip, gallery, index, false);
        if (!state->tables[index].standaloneExtractedRoot) continue;
        const RECT card = galleryCardRect(gallery, static_cast<int>(index));
        RECT corner{std::max(card.left, card.right -
                                      dpiPixels(GetDpiForWindow(gallery), 52)),
                    card.top, card.right,
                    std::min(card.bottom, card.top +
                                           dpiPixels(GetDpiForWindow(gallery), 52))};
        RECT visible{};
        IntersectRect(&visible, &corner, &client);
        TOOLINFOW tool{};
        tool.cbSize = sizeof(tool);
        tool.hwnd = gallery;
        tool.uId = index + 1;
        tool.rect = visible;
        SendMessageW(tooltip, TTM_NEWTOOLRECTW, 0,
                     reinterpret_cast<LPARAM>(&tool));
    }
}

void updateGalleryScroll(HWND window) {
    auto *view = galleryView(window);
    if (!view) return;
    RECT client = galleryViewport(window);
    refreshGalleryFilter(window);
    auto *state = reinterpret_cast<AppState *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (state) {
        const int size = state->workbench.galleryCardSize ? state->workbench.galleryCardSize :
            dpiLogical(GetDpiForWindow(window), galleryGrid(window).cardSize);
        for (int id : {IdSimpleGallerySmaller, IdSimpleGalleryFit, IdSimpleGalleryLarger}) {
            HWND button = GetDlgItem(state->window, id);
            const bool enabled = !state->tables.empty() && (id == IdSimpleGalleryFit ?
                state->workbench.galleryCardSize != 0 : id == IdSimpleGallerySmaller ? size > 64 : size < 256);
            if (button && (IsWindowEnabled(button) != FALSE) != enabled) EnableWindow(button, enabled);
        }
    }
    auto &bar = view->scrollbar;
    bar.page = std::max(1L, client.bottom - client.top);
    bar.total = kiki::launchpad::dashboard::squareCardGridHeight(galleryGrid(window));
    bar.position = std::clamp(bar.position, 0, bar.maximum());
    const UINT dpi = GetDpiForWindow(window);
    bar.track = {client.right - dpiPixels(dpi, 22), client.top + dpiPixels(dpi, 18),
                 client.right - dpiPixels(dpi, 4), client.bottom - dpiPixels(dpi, 18)};
}

void scrollGallery(HWND window, int position) {
    auto *view = galleryView(window);
    if (!view) return;
    updateGalleryScroll(window);
    view->scrollbar.position = std::clamp(position, 0, view->scrollbar.maximum());
    repositionGalleryConfigurationTooltips(window);
    InvalidateRect(window, nullptr, FALSE);
}

void ensureGallerySelectionVisible(HWND window) {
    updateGalleryScroll(window);
    auto *view = galleryView(window);
    const int selected = static_cast<int>(GetWindowLongPtrW(window, 0));
    if (!view || selected < 0) return;
    RECT client = galleryViewport(window);
    const RECT card = galleryCardRect(window, selected);
    if (IsRectEmpty(&card)) return;
    int position = view->scrollbar.position;
    if (card.top < client.top) position += card.top - client.top;
    else if (card.bottom > client.bottom) position += card.bottom - client.bottom;
    scrollGallery(window, position);
}

void resizeGalleryCards(AppState *state, int direction) {
    if (!state || state->tables.empty()) return;
    HWND window = GetDlgItem(state->window, IdSimpleTableList);
    const int previous = state->workbench.galleryCardSize;
    const int current = previous ? previous : dpiLogical(GetDpiForWindow(window), galleryGrid(window).cardSize);
    if ((direction > 0 && current >= 256) || (direction < 0 && current <= 64)) return;
    const int next = direction ? std::clamp(current + direction * 24, 64, 256) : 0;
    if (next == previous) return;
    state->workbench.galleryCardSize = next;
    std::wstring error;
    if (!kiki::native::workbench::saveSettings(state->paths, state->workbench, &error)) {
        state->workbench.galleryCardSize = previous;
        appendStatus(state, L"Could not save game icon size: " + error);
        return;
    }
    ensureGallerySelectionVisible(window);
    repositionGalleryConfigurationTooltips(window);
    InvalidateRect(window, nullptr, FALSE);
}

}  // namespace kiki::gadget_app
