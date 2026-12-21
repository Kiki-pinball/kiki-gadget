#pragma once

#include <cstddef>
#include <cstdint>

// Row schema for the generated SternGameCodeData.cpp tables. Rows are plain
// constant-initialized data so the generated file carries no logic and no
// static-construction order; SternGameCode.cpp materializes them lazily.
namespace kiki::native::stern::data {

struct SdImageRow {
    const wchar_t *gameId;
    const wchar_t *version;
    const wchar_t *platform;
    const wchar_t *edition;
    const wchar_t *title;
    const wchar_t *profileId;
    const wchar_t *url;
    std::uint64_t bytes;
    const char *sha1Hex;
    bool secure;
    const wchar_t *sizeLabel;
    const wchar_t *driveFileId;  // Kiki's Drive mirror copy; "" when none
    const wchar_t *packageFileName = L"";
    const wchar_t *packageDriveFileId = L"";
    std::uint64_t packageBytes = 0;
    const char *packageSha256 = "";
};

struct ManualLinkRow {
    const wchar_t *title;
    const wchar_t *edition;
    const wchar_t *url;
    std::uint64_t bytes;         // size of a cached PDF; 0 when none
    const char *sha256Hex;       // SHA-256 of a cached PDF; "" when none
};

extern const wchar_t *const kCapturedUtc;
extern const SdImageRow kSdImageRows[];
extern const std::size_t kSdImageRowCount;
extern const ManualLinkRow kManualLinkRows[];
extern const std::size_t kManualLinkRowCount;

}  // namespace kiki::native::stern::data
