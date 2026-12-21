#include "DriveArtifactCatalog.h"

#include "DriveArtifactDetail.h"

#include <algorithm>
#include <set>

namespace kiki::native::drive_artifact {
namespace {

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

bool selectNewest(const std::vector<Candidate> &candidates, Family family,
                  Candidate *selected, std::wstring *error) {
    if (candidates.empty()) {
        setError(error, std::wstring(L"The Google Drive folder does not contain ") +
                            detail::expectedName(family) + L".");
        return false;
    }
    const auto newest = std::max_element(
        candidates.begin(), candidates.end(),
        [](const Candidate &left, const Candidate &right) {
            return left.version < right.version;
        });
    const size_t newestCount = static_cast<size_t>(std::count_if(
        candidates.begin(), candidates.end(), [&](const Candidate &candidate) {
            return candidate.version == newest->version;
        }));
    if (newestCount != 1) {
        setError(error,
                 L"The Google Drive folder contains more than one package at "
                 L"the newest version. Kiki will not guess between them.");
        return false;
    }
    *selected = *newest;
    if (error) error->clear();
    return true;
}
}  // namespace

bool selectNewestFromFiles(const std::vector<File> &files, Family family,
                           Candidate *selected, std::wstring *error) {
    if (!selected) {
        setError(error, L"The artifact selection destination is missing.");
        return false;
    }
    *selected = {};
    std::vector<Candidate> candidates;
    std::set<std::string> seen;
    for (const auto &file : files) {
        Candidate candidate;
        if (!detail::validDriveFileId(file.id) ||
            !detail::parseName(file.name, family, &candidate) ||
            !seen.insert(file.id).second) continue;
        candidate.fileId = detail::widenAscii(file.id);
        candidate.fileName = detail::widenAscii(file.name);
        candidates.push_back(std::move(candidate));
    }
    return selectNewest(candidates, family, selected, error);
}

}  // namespace kiki::native::drive_artifact
