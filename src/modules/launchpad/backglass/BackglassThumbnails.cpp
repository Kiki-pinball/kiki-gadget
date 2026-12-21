#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "BackglassThumbnails.h"

#include "modules/updates/download/Download.h"
#include "platform/windows/CentralDataRoot.h"
#include "platform/windows/PortableEnvironment.h"

#include <windows.h>
/* The WIC GUIDs are defined in this translation unit so the factory is
 * reached through CoCreateInstance alone and the executable keeps its
 * Windows-system-imports contract without a windowscodecs import. */
#include <initguid.h>
#include <wincodec.h>
#include <gdiplus.h>

#include <algorithm>
#include <filesystem>
#include <unordered_map>
#include <utility>
#include <vector>

namespace kiki::native::backglass {
namespace {

constexpr std::uint64_t kMaximumThumbnailBytes = 8ULL * 1024 * 1024;

/* FNV-1a over the URL: short, stable, and collision-free enough for a
 * cache of a few dozen previews. */
std::wstring urlHash(const std::wstring &url) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (wchar_t character : url) {
        hash ^= static_cast<std::uint64_t>(character);
        hash *= 1099511628211ULL;
    }
    wchar_t text[17];
    swprintf_s(text, L"%016llx", static_cast<unsigned long long>(hash));
    return text;
}

struct DecodedImage {
    UINT width = 0;
    UINT height = 0;
    std::vector<BYTE> pixels;  // 32bpp premultiplied BGRA, top-down
};

template <typename T>
struct ComPointer {
    T *value = nullptr;
    ~ComPointer() { if (value) value->Release(); }
    T **operator&() { return &value; }
    T *operator->() const { return value; }
    explicit operator bool() const { return value != nullptr; }
};

bool decodeWithWic(const std::wstring &path, DecodedImage *image) {
    ComPointer<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                                CLSCTX_INPROC_SERVER, IID_IWICImagingFactory,
                                reinterpret_cast<void **>(&factory))))
        return false;
    ComPointer<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromFilename(
            path.c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnDemand, &decoder)))
        return false;
    ComPointer<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, &frame))) return false;
    ComPointer<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(&converter)) ||
        FAILED(converter->Initialize(frame.value, GUID_WICPixelFormat32bppPBGRA,
                                     WICBitmapDitherTypeNone, nullptr, 0.0,
                                     WICBitmapPaletteTypeCustom)))
        return false;
    UINT width = 0, height = 0;
    if (FAILED(converter->GetSize(&width, &height)) || !width || !height ||
        width > 4096 || height > 4096)
        return false;
    image->width = width;
    image->height = height;
    image->pixels.resize(static_cast<std::size_t>(width) * height * 4);
    return SUCCEEDED(converter->CopyPixels(
        nullptr, width * 4, static_cast<UINT>(image->pixels.size()),
        image->pixels.data()));
}

}  // namespace

std::wstring thumbnailCachePath(const std::wstring &thumbnailUrl) {
    const std::wstring root = centralDataRoot();
    if (root.empty() || thumbnailUrl.empty()) return {};
    return joinPath(joinPath(joinPath(root, L"cache"), L"vps-thumbnails"),
                    urlHash(thumbnailUrl) + L".img");
}

bool fetchThumbnail(const std::wstring &thumbnailUrl, std::wstring *error,
                    const DownloadProgress &progress) {
    const std::wstring path = thumbnailCachePath(thumbnailUrl);
    if (path.empty()) {
        if (error) *error = L"The thumbnail cache folder is unavailable.";
        return false;
    }
    if (regularFile(path)) return true;
    std::error_code ignored;
    std::filesystem::create_directories(
        std::filesystem::path(path).parent_path(), ignored);
    /* Downloads land in a per-process file so two windows fetching the
     * same preview never interleave writes into one cache entry. */
    const std::wstring partial = path + L"." +
        std::to_wstring(GetCurrentProcessId()) + L"." +
        std::to_wstring(GetCurrentThreadId()) + L".download";
    DeleteFileW(partial.c_str());
    std::uint64_t bytes = 0;
    if (!downloadFile(thumbnailUrl, partial, kMaximumThumbnailBytes, &bytes,
                      error, progress)) {
        DeleteFileW(partial.c_str());
        return false;
    }
    if (!MoveFileExW(partial.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(partial.c_str());
        return regularFile(path);
    }
    return true;
}

struct ThumbnailPainter::Impl {
    ULONG_PTR gdiplusToken = 0;
    bool comInitialized = false;
    // Destroy the GDI+ bitmap before the WIC pixels it references. A draw
    // keeps both alive even if a nested selection change evicts this URL.
    struct Image {
        DecodedImage decoded;
        std::unique_ptr<Gdiplus::Bitmap> bitmap;
    };
    std::unordered_map<std::wstring, std::shared_ptr<Image>> images;
    CachePath resolve;

    explicit Impl(CachePath path) : resolve(std::move(path)) {
        Gdiplus::GdiplusStartupInput input;
        if (Gdiplus::GdiplusStartup(&gdiplusToken, &input, nullptr) != Gdiplus::Ok)
            gdiplusToken = 0;
        const HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        comInitialized = SUCCEEDED(result);
    }

    ~Impl() {
        images.clear();
        if (gdiplusToken) Gdiplus::GdiplusShutdown(gdiplusToken);
        if (comInitialized) CoUninitialize();
    }

    std::shared_ptr<Image> lookup(const std::wstring &url) {
        // A decoder can pump messages. Reserve this URL before doing any
        // work, so a nested paint sees a placeholder, never a second load.
        // A failed load stays cached until forget() signals a new file.
        const auto [it, inserted] = images.try_emplace(url);
        if (!inserted) return it->second;
        auto image = std::make_shared<Image>();
        it->second = image;
        const std::wstring path = resolve(std::wstring(url));
        std::unique_ptr<Gdiplus::Bitmap> loaded;
        if (!path.empty() && regularFile(path)) {
            auto &decoded = image->decoded;
            if (decodeWithWic(path, &decoded)) {
                loaded = std::make_unique<Gdiplus::Bitmap>(
                    static_cast<INT>(decoded.width), static_cast<INT>(decoded.height),
                    static_cast<INT>(decoded.width * 4), PixelFormat32bppPARGB,
                    decoded.pixels.data());
            } else {
                decoded = {};
                loaded = std::make_unique<Gdiplus::Bitmap>(path.c_str(), FALSE);
            }
            if (loaded->GetLastStatus() != Gdiplus::Ok || !loaded->GetWidth() ||
                !loaded->GetHeight())
                loaded.reset();
        }
        image->bitmap = std::move(loaded);
        return image;
    }
};

ThumbnailPainter::ThumbnailPainter(CachePath resolve) : impl_(std::make_unique<Impl>(std::move(resolve))) {}
ThumbnailPainter::~ThumbnailPainter() = default;

bool ThumbnailPainter::draw(HDC device, const RECT &destination,
                            const std::wstring &thumbnailUrl) {
    if (!device || thumbnailUrl.empty() || !impl_->gdiplusToken) return false;
    const auto held = impl_->lookup(thumbnailUrl);
    auto *image = held->bitmap.get();
    if (!image) return false;
    const int width = std::max(1L, destination.right - destination.left);
    const int height = std::max(1L, destination.bottom - destination.top);
    const double scale = std::min(
        static_cast<double>(width) / image->GetWidth(),
        static_cast<double>(height) / image->GetHeight());
    const int drawWidth = std::max(1, static_cast<int>(image->GetWidth() * scale));
    const int drawHeight = std::max(1, static_cast<int>(image->GetHeight() * scale));
    Gdiplus::Graphics graphics(device);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    graphics.DrawImage(
        image,
        Gdiplus::Rect(destination.left + (width - drawWidth) / 2,
                      destination.top + (height - drawHeight) / 2, drawWidth,
                      drawHeight));
    return true;
}

void ThumbnailPainter::forget(const std::wstring &thumbnailUrl) {
    impl_->images.erase(thumbnailUrl);
}

}  // namespace kiki::native::backglass
