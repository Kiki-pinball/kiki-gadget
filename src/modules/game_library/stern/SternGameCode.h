#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::stern {

// One Stern SD-card download as listed on Stern's site when the catalog was
// captured. Premium and LE list the same download, so several entries may
// share a url.
struct SdImage {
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

struct ManualLink {
    std::wstring title;
    std::wstring edition;
    std::wstring url;
    std::uint64_t bytes = 0;
    std::string sha256Hex;
};

const std::vector<SdImage> &sdImageCatalog();
// An untagged refresh can only use the unique compiled platform of the
// matching card type. A missing or ambiguous match has no fallback.
std::wstring_view sdImagePlatform(bool secure);
bool supportsSdImage(std::wstring_view platform, bool secure);
const std::vector<ManualLink> &manualCatalog();
std::wstring_view catalogCapturedUtc();

const SdImage *findSdImage(std::wstring_view profileId);
// Internal directory from Stern's image name, which can differ from the profile.
std::wstring imageGameDirectory(const SdImage &image);
// Legacy Spike 1 identities remain recognizable, but are owned by VPX/PinMAME.
bool isSpike1Profile(std::wstring_view profileId);
std::vector<const SdImage *> sdImagesForGame(std::wstring_view gameId);
// Edition fallback: an LE request accepts the shared Premium manual, and any
// edition finally accepts whichever manual the title has.
const ManualLink *findManual(std::wstring_view title, std::wstring_view edition);

}  // namespace kiki::native::stern
