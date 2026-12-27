#pragma once

#include <cstdint>
#include <string>

namespace kiki::native {

struct GameDownloadOffer {
    std::wstring gameId;
    std::wstring version;
    std::wstring platform;
    std::wstring edition;
    std::wstring title;
    std::wstring profileId;  // empty when Kiki had no profile for this version
    std::wstring url;
    std::uint64_t bytes = 0;
    std::string sha1Hex;
    bool secure = false;
    std::wstring sizeLabel;
    std::wstring driveFileId;  // empty when Kiki's Drive mirror has no copy
    std::wstring packageFileName = {};
    std::wstring packageDriveFileId = {};
    std::uint64_t packageBytes = 0;
    std::string packageSha256 = {};
};

} // namespace kiki::native
