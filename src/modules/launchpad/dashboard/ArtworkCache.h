#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <memory>
#include <string>

namespace kiki::launchpad::dashboard {

class ArtworkCache {
public:
    struct Impl;
    struct Statistics {
        size_t rasterizations = 0, rasterBytes = 0;
        size_t pendingRequests = 0, completedBytes = 0;
    };
    Statistics statistics() const;
    ArtworkCache();
    ~ArtworkCache();
    ArtworkCache(const ArtworkCache &) = delete;
    ArtworkCache &operator=(const ArtworkCache &) = delete;

    bool drawCoverImage(HDC device, const RECT &destination,
                        const std::wstring &path);
    // UI-thread handoff. Cold draws queue work and return false until service
    // adopts the completed pixels. Only true results require repainting.
    bool service();
    bool busy() const;
    bool loading(const std::wstring &path) const;
    bool canLoad(const std::wstring &path);
    void forget(const std::wstring &path);

private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace kiki::launchpad::dashboard
