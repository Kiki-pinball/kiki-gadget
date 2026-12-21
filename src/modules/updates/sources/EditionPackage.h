#pragma once

#include <string>
#include <vector>

// The packages of an edition that updates from a Shared Library folder: which
// file of the folder listing it installs. No network or file access here.
namespace kiki::native::edition_package {

struct File {
    std::wstring id, name;
    bool folder = false;
    std::string sha256;  // as the gateway lists it, possibly empty
};

struct Package {
    std::wstring id, name;
    std::string version;  // the tag without "v"
    std::string sha256;
};

enum class Choice { Found, None, Ambiguous };

// A version a release can have, as the release tools write it: two to four
// numbers of at most 65535 without leading zeros, an optional pre-release as
// ReleaseVersion.h reads it, at most 32 characters.
bool releaseVersion(const std::string &version);

// <prefix>v<version>-x64.zip
std::wstring packageName(const std::string &prefix, const std::string &version);

// Among the files named exactly <prefix>v<version>-x64.zip, with a version
// releaseVersion accepts, the newest version. Everything else in the folder is ignored.
// Two files of the newest version make the choice Ambiguous rather than
// picking one. The listed SHA-256 is passed on unchecked: the caller
// refuses a package without one.
Choice newest(const std::vector<File> &files, const std::string &prefix, Package *package);

// The one file named exactly <prefix>v<version>-x64.zip for this version,
// whatever newer or older versions the folder holds. Two such files make the
// choice Ambiguous.
Choice exact(const std::vector<File> &files, const std::string &prefix, const std::string &version, Package *package);

}  // namespace kiki::native::edition_package
