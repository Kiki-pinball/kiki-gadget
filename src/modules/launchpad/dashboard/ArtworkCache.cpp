#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "ArtworkCache.h"
#include "platform/windows/WicImage.h"

#include <wtypes.h>
#include <gdiplus.h>

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <list>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <vector>

namespace kiki::launchpad::dashboard {

struct ArtworkCache::Impl {
    struct Request {
        std::wstring path;
        int width = 0, height = 0;
        std::uint64_t generation = 0;
        size_t bytes() const { return static_cast<size_t>(width) * height * 4; }
        bool same(const Request &other) const {
            return path == other.path && width == other.width &&
                   height == other.height && generation == other.generation;
        }
    };
    struct Raster {
        Request request;
        std::vector<std::uint32_t> pixels;
    };
    struct Failure { Request request; ULONGLONG retryAfter = 0; };
    static constexpr size_t budget = 64u * 1024u * 1024u;
    static constexpr size_t maximumVariants = 256;
    static constexpr size_t maximumCompleted = 24;
    static constexpr size_t maximumRequests = 32;
    std::list<Raster> rasters;
    std::deque<Failure> failures;
    std::unordered_map<std::wstring, std::uint64_t> generations;
    size_t rasterBytes = 0;
    ULONG_PTR gdiplusToken = 0;
    bool startupAttempted = false;

    mutable std::mutex mutex;
    std::condition_variable wake;
    std::thread worker;
    bool stopping = false;
    std::deque<Request> requests;
    std::optional<Request> active;
    std::deque<Raster> completed;
    size_t completedBytes = 0;
    size_t rasterizations = 0;

    ~Impl() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
            requests.clear();
        }
        wake.notify_one();
        if (worker.joinable()) worker.join();
        rasters.clear();
        completed.clear();
        if (gdiplusToken) Gdiplus::GdiplusShutdown(gdiplusToken);
    }

    bool initialize() {
        if (startupAttempted) return gdiplusToken != 0;
        startupAttempted = true;
        Gdiplus::GdiplusStartupInput input;
        return Gdiplus::GdiplusStartup(&gdiplusToken, &input, nullptr) == Gdiplus::Ok;
    }

    static Raster render(const Request &request) {
        Raster result{request, {}};
        // All decoding, source images, and compositing belong to this worker.
        // Only plain premultiplied pixels cross the handoff to the UI thread.
        native::wic_image::Image decoded;
        if (!native::wic_image::decode(request.path, &decoded)) return result;
        Gdiplus::Bitmap image(decoded.width, decoded.height, decoded.width * 4,
                             PixelFormat32bppPARGB, decoded.pixels.data());
        if (image.GetLastStatus() != Gdiplus::Ok || !image.GetWidth() || !image.GetHeight())
            return result;
        const int width = request.width, height = request.height;
        result.pixels.resize(request.bytes() / 4);
        Gdiplus::Bitmap bitmap(width, height, width * 4, PixelFormat32bppPARGB,
                              reinterpret_cast<BYTE *>(result.pixels.data()));
        if (bitmap.GetLastStatus() != Gdiplus::Ok) {
            return Raster{request, {}};
        }
        const double destinationRatio = static_cast<double>(width) / height;
        const double imageRatio = static_cast<double>(image.GetWidth()) / image.GetHeight();
        Gdiplus::RectF source(0, 0, static_cast<Gdiplus::REAL>(image.GetWidth()),
                             static_cast<Gdiplus::REAL>(image.GetHeight()));
        if (imageRatio > destinationRatio) {
            source.Width = static_cast<Gdiplus::REAL>(image.GetHeight() * destinationRatio);
            source.X = (image.GetWidth() - source.Width) / 2.0f;
        } else {
            source.Height = static_cast<Gdiplus::REAL>(image.GetWidth() / destinationRatio);
            source.Y = (image.GetHeight() - source.Height) / 2.0f;
        }
        Gdiplus::Graphics graphics(&bitmap);
        graphics.Clear(Gdiplus::Color(0, 0, 0, 0));
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        if (graphics.DrawImage(&image, Gdiplus::Rect(0, 0, width, height),
                source.X, source.Y, source.Width, source.Height, Gdiplus::UnitPixel) != Gdiplus::Ok) {
            // Destroy the GDI+ wrappers before releasing their backing pixels.
            return Raster{request, {}};
        }
        Gdiplus::SolidBrush tint(Gdiplus::Color(32, 20, 8, 28));
        graphics.FillRectangle(&tint, 0, 0, width, height);
        const int captionTop = height * 58 / 100;
        Gdiplus::SolidBrush caption(Gdiplus::Color(178, 19, 9, 26));
        graphics.FillRectangle(&caption, 0, captionTop, width, height - captionTop);
        graphics.Flush(Gdiplus::FlushIntentionSync);
        return result;
    }

    void run() {
        for (;;) {
            Request request;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait(lock, [&] {
                    return stopping || (!requests.empty() &&
                        completed.size() < maximumCompleted &&
                        completedBytes + requests.front().bytes() <= budget);
                });
                if (stopping) return;
                request = std::move(requests.front());
                requests.pop_front();
                active = request;
            }
            Raster result{request, {}};
            try { result = render(request); }
            catch (...) { /* A failed image must not terminate the application. */ }
            {
                std::lock_guard<std::mutex> lock(mutex);
                active.reset();
                if (stopping) return;
                if (!result.pixels.empty()) ++rasterizations;
                completedBytes += result.pixels.size() * 4;
                completed.push_back(std::move(result));
            }
        }
    }

    void queue(const Request &request) {
        std::lock_guard<std::mutex> lock(mutex);
        if ((active && active->same(request)) ||
            std::any_of(requests.begin(), requests.end(), [&](const auto &item) { return item.same(request); }) ||
            std::any_of(completed.begin(), completed.end(), [&](const auto &item) { return item.request.same(request); }))
            return;
        // A resizing window needs its latest sizes, not every intermediate one.
        // Keep two per path to accommodate both the selected card and gallery.
        size_t samePath = 0;
        for (const auto &item : requests) if (item.path == request.path) ++samePath;
        if (samePath >= 2) {
            const auto old = std::find_if(requests.begin(), requests.end(),
                [&](const auto &item) { return item.path == request.path; });
            requests.erase(old);
        }
        if (requests.size() >= maximumRequests) requests.pop_front();
        requests.push_back(request);
        if (!worker.joinable()) worker = std::thread([this] { run(); });
        wake.notify_one();
    }
};

ArtworkCache::ArtworkCache() : impl_(std::make_unique<Impl>()) {}
ArtworkCache::~ArtworkCache() = default;

bool ArtworkCache::drawCoverImage(HDC device, const RECT &destination,
                                  const std::wstring &path) {
    if (!device || path.empty() || !impl_->initialize()) return false;
    const auto width = static_cast<std::int64_t>(destination.right) - destination.left;
    const auto height = static_cast<std::int64_t>(destination.bottom) - destination.top;
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384 ||
        static_cast<std::uint64_t>(width * height * 4) > Impl::budget) return false;
    const Impl::Request request{path, static_cast<int>(width), static_cast<int>(height),
                                impl_->generations[path]};
    for (auto entry = impl_->rasters.begin(); entry != impl_->rasters.end(); ++entry) {
        if (!entry->request.same(request)) continue;
        Gdiplus::Bitmap bitmap(request.width, request.height, request.width * 4,
            PixelFormat32bppPARGB, reinterpret_cast<BYTE *>(entry->pixels.data()));
        Gdiplus::Graphics graphics(device);
        const auto status = graphics.DrawImage(&bitmap, destination.left, destination.top,
                                                request.width, request.height);
        impl_->rasters.splice(impl_->rasters.begin(), impl_->rasters, entry);
        return status == Gdiplus::Ok;
    }
    const auto now = GetTickCount64();
    for (const auto &failure : impl_->failures)
        if (failure.request.same(request) && now < failure.retryAfter) return false;
    impl_->queue(request);
    return false;
}

bool ArtworkCache::service() {
    std::deque<Impl::Raster> completed;
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        completed.swap(impl_->completed);
        impl_->completedBytes = 0;
    }
    if (completed.empty()) return false;
    impl_->wake.notify_one();
    bool changed = false;
    for (auto &raster : completed) {
        if (raster.request.generation != impl_->generations[raster.request.path]) continue;
        changed = true;
        if (raster.pixels.empty()) {
            while (impl_->failures.size() >= Impl::maximumRequests) impl_->failures.pop_front();
            impl_->failures.push_back({std::move(raster.request), GetTickCount64() + 5000});
            continue;
        }
        const auto bytes = raster.pixels.size() * 4;
        while (!impl_->rasters.empty() &&
               (impl_->rasterBytes + bytes > Impl::budget ||
                impl_->rasters.size() >= Impl::maximumVariants)) {
            impl_->rasterBytes -= impl_->rasters.back().pixels.size() * 4;
            impl_->rasters.pop_back();
        }
        impl_->rasterBytes += bytes;
        impl_->rasters.push_front(std::move(raster));
    }
    return changed;
}

bool ArtworkCache::busy() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->active || !impl_->requests.empty() || !impl_->completed.empty();
}

bool ArtworkCache::loading(const std::wstring &path) const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return (impl_->active && impl_->active->path == path) ||
        std::any_of(impl_->requests.begin(), impl_->requests.end(),
            [&](const auto &item) { return item.path == path; }) ||
        std::any_of(impl_->completed.begin(), impl_->completed.end(),
            [&](const auto &item) { return item.request.path == path; });
}

bool ArtworkCache::canLoad(const std::wstring &path) {
    if (path.empty() || !impl_->initialize()) return false;
    native::wic_image::Image decoded;
    return native::wic_image::decode(path, &decoded);
}

void ArtworkCache::forget(const std::wstring &path) {
    ++impl_->generations[path];
    for (auto entry = impl_->rasters.begin(); entry != impl_->rasters.end();) {
        if (entry->request.path == path) {
            impl_->rasterBytes -= entry->pixels.size() * 4;
            entry = impl_->rasters.erase(entry);
        } else ++entry;
    }
    impl_->failures.erase(std::remove_if(impl_->failures.begin(), impl_->failures.end(),
        [&](const auto &item) { return item.request.path == path; }), impl_->failures.end());
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->requests.erase(std::remove_if(impl_->requests.begin(), impl_->requests.end(),
            [&](const auto &item) { return item.path == path; }), impl_->requests.end());
        for (auto entry = impl_->completed.begin(); entry != impl_->completed.end();) {
            if (entry->request.path == path) {
                impl_->completedBytes -= entry->pixels.size() * 4;
                entry = impl_->completed.erase(entry);
            } else ++entry;
        }
    }
    impl_->wake.notify_one();
}

ArtworkCache::Statistics ArtworkCache::statistics() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return {impl_->rasterizations, impl_->rasterBytes,
            impl_->requests.size() + (impl_->active ? 1u : 0u), impl_->completedBytes};
}

}  // namespace kiki::launchpad::dashboard
