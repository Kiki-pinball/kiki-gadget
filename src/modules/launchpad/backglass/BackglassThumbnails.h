#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <functional>
#include <memory>
#include <string>
#include "modules/updates/download/Download.h"

/* Preview images for backglass rows. The spreadsheet serves webp, which
 * GDI+ cannot read, so decoding goes through Windows Imaging Component
 * (present since Windows 7; the webp codec ships with Windows 10 1809 and
 * later) and falls back to GDI+ for png/jpg. Files land in a disk cache
 * under the central data root so a reopened window paints at once. */
namespace kiki::native::backglass {

/* Where the cached image for a thumbnail URL lives; the name is a hash of
 * the URL so unusual characters never reach the file system. */
std::wstring thumbnailCachePath(const std::wstring &thumbnailUrl);

/* Separate generated previews from the old cache of full Drive images. */
inline std::wstring translitePreviewKey(const std::wstring &fileId) {
    return L"kiki-translite-preview-v1:" + fileId;
}

/* Downloads the image to its cache path when absent. Safe on any thread. */
bool fetchThumbnail(const std::wstring &thumbnailUrl, std::wstring *error,
                    const DownloadProgress &progress = {});

class ThumbnailPainter {
public:
    using CachePath = std::function<std::wstring(const std::wstring &)>;
    explicit ThumbnailPainter(CachePath resolve = thumbnailCachePath);
    ~ThumbnailPainter();
    ThumbnailPainter(const ThumbnailPainter &) = delete;
    ThumbnailPainter &operator=(const ThumbnailPainter &) = delete;

    /* Paints the cached image letterboxed inside `destination`. Returns
     * false when no decodable image is cached yet; the caller paints its
     * own placeholder. UI thread only. */
    bool draw(HDC device, const RECT &destination,
              const std::wstring &thumbnailUrl);
    void forget(const std::wstring &thumbnailUrl);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace kiki::native::backglass
