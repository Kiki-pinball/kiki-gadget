#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "Relink.h"
#include "RelinkDetail.h"

namespace fs = std::filesystem;

namespace kiki::native::relink {

bool repair(const std::wstring &rootValue, const std::wstring &oldRootValue,
            const std::wstring &newRootValue, std::uint64_t *count,
            std::wstring *error) {
    if (!count) return false;
    *count = 0;
    const fs::path root(detail::absolute(rootValue));
    const std::wstring oldRoot = detail::absolute(oldRootValue);
    const std::wstring oldPhysical = detail::physicalOldSpelling(oldRootValue);
    const std::wstring newRoot = detail::absolute(newRootValue);
    std::error_code failure;
    if (!fs::is_directory(root, failure) || oldRoot.empty() ||
        fs::path(oldRoot).parent_path().empty() ||
        !fs::is_directory(newRoot, failure)) {
        detail::setError(error, L"Relink requires an existing root/new root and a non-root --from path.");
        return false;
    }
    std::vector<detail::Junction> junctions;
    if (!detail::scan(root, &junctions, error)) return false;
    std::wstring errors;
    for (const detail::Junction &junction : junctions) {
        const std::wstring target = detail::absolute(junction.target);
        size_t matched = 0;
        if (!detail::prefixMatch(target, oldRoot, &matched) &&
            !detail::prefixMatch(target, oldPhysical, &matched)) continue;
        const std::wstring replacementTarget = newRoot + target.substr(matched);
        const fs::path replacement = junction.path.wstring() + L".kiki-relink";
        const fs::path original = junction.path.wstring() +
                                  L".kiki-relink-original";
        std::wstring localError;
        if (fs::exists(replacement, failure) || fs::exists(original, failure) ||
            !createJunction(replacementTarget, replacement.wstring(),
                            &localError)) {
            errors += junction.path.wstring() + L": " + localError + L"; ";
            continue;
        }
        if (!MoveFileExW(junction.path.c_str(), original.c_str(),
                         MOVEFILE_WRITE_THROUGH)) {
            RemoveDirectoryW(replacement.c_str());
            errors += junction.path.wstring() + L": cannot stage original; ";
            continue;
        }
        if (!MoveFileExW(replacement.c_str(), junction.path.c_str(),
                         MOVEFILE_WRITE_THROUGH)) {
            MoveFileExW(original.c_str(), junction.path.c_str(),
                        MOVEFILE_WRITE_THROUGH);
            RemoveDirectoryW(replacement.c_str());
            errors += junction.path.wstring() + L": cannot publish replacement; ";
            continue;
        }
        if (!RemoveDirectoryW(original.c_str())) {
            errors += original.wstring() + L": cannot remove original backup; ";
            continue;
        }
        ++*count;
    }
    junctions.clear();
    if (!detail::scan(root, &junctions, error)) return false;
    for (const detail::Junction &junction : junctions)
        if (GetFileAttributesW(junction.path.c_str()) == INVALID_FILE_ATTRIBUTES)
            errors += junction.path.wstring() + L" still dangles (target " +
                      junction.target + L"); ";
    if (!errors.empty()) {
        detail::setError(error, errors);
        return false;
    }
    return true;
}

}  // namespace kiki::native::relink
