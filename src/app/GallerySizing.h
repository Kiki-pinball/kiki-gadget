#pragma once
#include <string>
#include <vector>
#include "platform/windows/SlimScrollBar.h"
namespace kiki::gadget_app {
struct AppState;
inline constexpr wchar_t kGalleryViewProperty[] = L"KikiGalleryView";
struct GalleryView {
    kiki::native::slim_scroll_bar::Bar scrollbar;
    int wheel = 0;
    HWND search = nullptr;
    std::wstring query;
    std::vector<int> visible;
};
inline GalleryView *galleryView(HWND window) {
    return reinterpret_cast<GalleryView *>(GetPropW(window, kGalleryViewProperty));
}
RECT galleryViewport(HWND window);
void refreshGalleryFilter(HWND window);
void updateGalleryScroll(HWND window);
void scrollGallery(HWND window, int position);
void ensureGallerySelectionVisible(HWND window);
void resizeGalleryCards(AppState *state, int direction);
} // namespace kiki::gadget_app
