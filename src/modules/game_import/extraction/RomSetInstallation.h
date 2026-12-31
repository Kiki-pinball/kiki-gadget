#pragma once

#include "RawImageExtraction.h"

#include <cstdint>
#include <string>
#include <vector>

// Installs a supported SD-card image as one self-contained ROM set, <set>.zip (see
// rom_set/RomSet.h). Files go from the card's filesystems straight into the
// set: nothing is extracted, so the ROM folder needs no case-sensitive
// directories and gets no loose game files.
namespace kiki::native::rom_set_install {

struct Result {
    // Detected platform, when known.
    std::string platform;
    std::wstring setPath;
    std::string setName;
    std::string gameId;
    std::string version;
    std::string gameDirectory;
    std::uint64_t files = 0;
    std::uint64_t links = 0;
    std::uint64_t bytes = 0;
    bool vpmu = false;
    bool needsProfile = false; // An otherwise valid compact set with no known base name.
};

// Hosts may resolve profile aliases after reading the card identity.
using SetNameResolver = std::function<bool(const Result &, std::string *, std::wstring *)>;

// Locate the common guest libraries in a local Kiki set or a previously
// prepared companion. Installation verifies each borrowed library by SHA-256.
std::wstring vpmuLibrarySource(const std::wstring &candidate);

// Only interactive VPMU imports opt into the automatic support lookup.
struct AutomaticSupport {
    std::vector<std::wstring> candidates;
    bool unavailable = false;
    std::string selectedSet{}; // User's base set for an unlabelled compact ZIP.
};

// Reuse a local set intact and verify its CRCs and identity.
bool installPreparedSet(const std::wstring &source, const std::wstring &imagesDirectory,
                        Result *result, std::wstring *error,
                        const extract::ProgressCallback &progress = {},
                        const SetNameResolver &resolveName = {},
                        const std::wstring &librarySource = {},
                        AutomaticSupport *support = nullptr);

// Recognize a playable stored ZIP or a legacy Stern bundle by its members.
// Independent native packages stay with the native package installer.
bool archiveSource(const std::wstring &path, Result *identity, std::wstring *error);

// Import an existing set without unpacking it, or stream a legacy package
// into a set. A member transfer is an owned, already source-verified download.
// It must contain the gateway receipt and match the selected game and version.
struct MemberTransfer {
    std::string gameDirectory;
    std::string version;
};
bool installFromArchive(const std::wstring &archive, const std::wstring &imagesDirectory,
                        Result *result, std::wstring *error,
                        const extract::ProgressCallback &progress = {},
                        const MemberTransfer *member = nullptr,
                        const std::wstring &librarySource = {});

// Writes one verified ZIP from a raw card or a ZIP holding one card.
// A temporary expansion can be handed back only for a key retry.
bool installFromImage(const std::wstring &image,
                      const std::wstring &imagesDirectory, Result *result,
                      std::wstring *error,
                      const extract::ProgressCallback &progress = {},
                      std::wstring *keptImage = nullptr,
                      const Result *expected = nullptr,
                      const std::wstring &keyPath = {},
                      const SetNameResolver &resolveName = {});

}  // namespace kiki::native::rom_set_install
