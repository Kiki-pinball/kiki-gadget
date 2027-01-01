#pragma once

#include "Package.h"

#include <string>
#include <string_view>

namespace kiki::native::package {

// Game metadata only. No executable digest or package key is needed.
struct SidxIdentity {
    std::string gameId;
    // Dotted. For a valid identity this is the file-name slug re-dotted
    // ("1_04_0" -> "1.04.0"), which keeps Stern's zero-padded spelling that
    // Kiki profile ids and release notes use; the header stores the version
    // as three bytes and can only yield "1.4.0". An invalid identity keeps the
    // header's dotted version so callers can still report what was read.
    std::string version;
    std::string versionSlug;  // underscored, from the file name
    bool valid = false;
};

// Splits a .sidx file name (a ".sidx" suffix is stripped case-insensitively
// when present) at the last dash. Returns whether the stem contains a dash;
// either half may still be empty. Outputs may be null.
bool splitSidxFileName(std::string_view fileName, std::string *gameId,
                       std::string *versionSlug);

// Whether an underscored file-name slug (one to three numeric parts, missing
// parts read as zero) names the same version as the dotted three-part
// package header version.
bool sidxVersionsMatch(std::string_view slug, std::string_view dottedVersion);

// The dotted spelling of an underscored slug, padded to three parts with
// zeros ("1_04_0" -> "1.04.0", "1_14" -> "1.14.0"). Digits are kept exactly
// as written so zero padding survives. Empty when the slug is not one to
// three numeric parts.
std::string dottedVersionFromSlug(std::string_view slug);

// Whether two dotted three-part versions name the same version numerically,
// so "1.04.0" and "1.4.0" agree. Identities recorded before the slug spelling
// was adopted still compare equal to freshly inspected roots.
bool dottedVersionsMatch(std::string_view left, std::string_view right);

// Prefer a versioned index. An unversioned alias is useful when it is the
// only index and agrees with the internal GAME header.
bool selectGameIndex(const std::vector<std::string> &names, std::string *selected,
                     std::string *reason);

// SPIKE 2 can use the game and version in a directory entry without
// opening the package index or reading the file records.
SidxIdentity versionedIndexHint(std::string_view fileName, std::string *gameDirectory);

SidxIdentity resolveSidxIdentity(std::string_view fileName,
                                 const SidxHeader &header, std::string *reason = nullptr);

}  // namespace kiki::native::package
