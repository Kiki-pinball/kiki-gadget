#pragma once

#include "RomBundle.h"

#include "../zip/Zip.h"

#include <string_view>
#include <vector>

namespace kiki::native::rom_bundle::detail {

constexpr std::uint64_t kMaximumExpandedBytes =
    128ULL * 1024 * 1024 * 1024;
constexpr std::uint64_t kMaximumManifestBytes = 64ULL * 1024;
constexpr const char *kManifestName = ".kiki-rom.json";

bool versionsMatch(std::string_view installed, std::string_view expected,
                   bool native);
bool parseManifest(std::string_view text, Manifest *manifest,
                   std::wstring *error);
bool validateArchiveLayout(const std::vector<zip::ArchiveMember> &members,
                           std::wstring *error);

}  // namespace kiki::native::rom_bundle::detail
