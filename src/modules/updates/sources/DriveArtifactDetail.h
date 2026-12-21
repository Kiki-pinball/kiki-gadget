#pragma once

#include "DriveArtifactCatalog.h"

#include <initializer_list>

namespace kiki::native::drive_artifact::detail {

std::string lowerAscii(std::string_view value);
bool validDriveFileId(std::string_view value);
bool unsignedNumber(std::string_view value, std::uint64_t *number);
bool validShortCommit(std::string_view value);
bool dottedVersion(std::string_view value,
                   std::vector<std::uint64_t> *version);
bool containsEveryAscii(
    std::string_view value,
    std::initializer_list<std::string_view> required);
bool versionAfterMarker(std::string_view value,
                        std::vector<std::uint64_t> *version,
                        std::string_view *versionText,
                        size_t *versionEnd = nullptr);
bool eightDigitDateAfter(std::string_view value, size_t cursor,
                         std::uint64_t *date);
bool between(std::string_view name, std::string_view prefix,
             std::string_view suffix, std::string_view *middle);
bool parseName(std::string_view name, Family family, Candidate *candidate);
const wchar_t *expectedName(Family family);
std::wstring widenAscii(std::string_view value);

}  // namespace kiki::native::drive_artifact::detail
