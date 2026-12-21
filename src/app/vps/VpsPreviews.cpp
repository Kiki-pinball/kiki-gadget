#include "VpsBrowser.h"
#include <algorithm>

namespace kiki::gadget_app::vps_ui {
namespace {
struct PreviewWindow final : Panel {
    vps::ThumbnailPainter &images;
    std::wstring url;
    PreviewWindow(const VpsBrowser &view, vps::ThumbnailPainter &painter)
        : Panel({}, view.palette, 520, 716), images(painter), url(view.release()->thumbnailUrl) {
        title = view.release()->gameName;
    }
    void setup() override {}
    void arrange() override {}
    void command(int, int) override {}
    void draw(Surface2D &s) override {
        s.text(24, 34, title, 23, colors.text, true, DWRITE_TEXT_ALIGNMENT_LEADING, 416, 18);
        s.box(24, 72, 472, 620, colors.well, 9, colors.line);
    }
    void photos(HDC dc) override { images.draw(dc, pixels({30, 78, 460, 608}), url); }
};
}

std::wstring VpsBrowser::artwork(const Match &match) const {
    const auto &g = database.games[match.game];
    if (!g.imageUrl.empty()) return g.imageUrl;
    return g.tables[match.releases.front()].thumbnailUrl;
}

void VpsBrowser::rowPhoto(const DRAWITEMSTRUCT &item) {
    if (item.itemID >= matches.size()) return;
    const auto url = artwork(matches[item.itemID]);
    if (!visible.count(url)) return;
    RECT image = pixels({14, 12, 82, 48});
    OffsetRect(&image, 0, item.rcItem.top);
    preview.draw(item.hDC, image, url);
}

void VpsBrowser::photos(HDC dc) {
    const auto *r = release();
    if (!r || r->thumbnailUrl.empty()) return;
    const auto url = r->thumbnailUrl;
    const bool shown = preview.draw(dc, pixels({759, 179, 134, 240}), url);
    const auto area = pixels(shown ? Bounds{862, 385, 28, 28} : Bounds{759, 180, 134, 238});
    renderer.draw(dc, area, sx(), sy(), [&](auto &target, auto &write) {
        Surface2D s(target, write);
        s.clear(shown ? colors.well : colors.selected);
        if (shown) symbol(s, Icon::Expand, 876, 399, colors.text, colors.well);
        else s.text(826, 298, failed.count(url) || cached.count(url) ? L"No preview" : L"Loading…",
                    14, colors.muted, false, DWRITE_TEXT_ALIGNMENT_CENTER, 128);
    });
}

void VpsBrowser::showPreview() {
    if (!release() || release()->thumbnailUrl.empty()) return;
    const auto &url = release()->thumbnailUrl;
    if (!cached.count(url)) {
        if (failed.erase(url)) servicePreview();
        return;
    }
    PreviewWindow(*this, preview).open(window);
}

void VpsBrowser::servicePreview() {
    if (stopImages || !ready) return;
    // Only decode the visible rows plus the selected playfield. A scroll
    // changes the queue itself, so a slow network never builds up a backlog.
    std::vector<std::wstring> queue;
    if (const auto *r = release()) queue.push_back(r->thumbnailUrl);
    const int first = static_cast<int>(SendMessageW(control(Games), LB_GETTOPINDEX, 0, 0));
    for (int i = first; i >= 0 && i < first + 7 && i < static_cast<int>(matches.size()); ++i)
        queue.push_back(artwork(matches[i]));
    const std::set<std::wstring> next(queue.begin(), queue.end());
    if (visible != next) {
        for (const auto &url : visible) if (!next.count(url)) preview.forget(url);
        visible = next;
        InvalidateRect(control(Games), nullptr, FALSE);
    }
    if (previewWorker.joinable()) {
        if (!previewFinished.load()) return;
        previewWorker.join();
        (downloadedPreview ? cached : failed).insert(fetching);
        preview.forget(fetching);
        if (visible.count(fetching)) redraw();
    }
    for (const auto &url : queue) {
        if (url.rfind(L"https://", 0) != 0 || cached.count(url) || failed.count(url)) continue;
        fetching = url;
        previewFinished = false;
        previewWorker = std::thread([this, url] {
            try {
                std::wstring ignored;
                downloadedPreview = vps::fetchThumbnail(url, &ignored, [this](std::uint64_t) { return !stopImages.load(); });
            } catch (...) { downloadedPreview = false; }
            previewFinished = true;
        });
        break;
    }
}
} // namespace kiki::gadget_app::vps_ui
