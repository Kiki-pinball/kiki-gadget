#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "../GameDownloadOffer.h"

namespace kiki::native::stern {

using SdImage = GameDownloadOffer;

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
