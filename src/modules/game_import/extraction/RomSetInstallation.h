#pragma once

#include "RawImageExtraction.h"

#include <cstdint>
#include <string>

// Installs a supported SD-card image as one self-contained ROM set, <set>.zip (see
// rom_set/RomSet.h). Files go from the card's filesystems straight into the
// set: nothing is extracted, so the ROM folder needs no case-sensitive
// directories and gets no loose game files.
namespace kiki::native::rom_set_install {

inline constexpr char spike2TableRoms[] = "pinmame/roms";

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
};

// Hosts may resolve profile aliases after reading the card identity.
using SetNameResolver = std::function<bool(const Result &, std::string *, std::wstring *)>;

// Table installs publish SPIKE 2 sets in pinmame/roms. Explicit export folders stay literal.
// Existing compact sets keep their original bytes and edition name.
// New SPIKE 2 installs from full archives use the compact layout too.
bool installPreparedSet(const std::wstring &source, const std::wstring &imagesDirectory,
                        Result *result, std::wstring *error,
                        const extract::ProgressCallback &progress = {},
                        const SetNameResolver &resolveName = {},
                        const std::wstring &tableDirectory = {});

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
                        const MemberTransfer *member = nullptr);

// Writes one ROM set from a raw card or a ZIP holding one card.
// A temporary expansion can be handed back only for a key retry.
bool installFromImage(const std::wstring &image,
                      const std::wstring &imagesDirectory, Result *result,
                      std::wstring *error,
                      const extract::ProgressCallback &progress = {},
                      std::wstring *keptImage = nullptr,
                      const Result *expected = nullptr,
                      const std::wstring &keyPath = {},
                      const SetNameResolver &resolveName = {},
                      const std::wstring &tableDirectory = {});

}  // namespace kiki::native::rom_set_install
