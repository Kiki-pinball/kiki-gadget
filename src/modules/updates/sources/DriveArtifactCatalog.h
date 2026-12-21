#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::drive_artifact {

enum class Family {
    KikiVpxSupport,
    VisualPinball,
    DeadpoolTable,
};

struct Candidate {
    std::wstring fileId;
    std::wstring fileName;
    std::wstring versionLabel;
    std::vector<std::uint64_t> version;
};

struct File {
    std::string id;
    std::string name;
};

// Returns an empty version for unsupported Windows VPX package names.
std::vector<std::uint64_t> visualPinballVersion(std::string_view name);

bool selectNewestFromFiles(const std::vector<File> &files, Family family,
                           Candidate *selected, std::wstring *error = nullptr);

}  // namespace kiki::native::drive_artifact
