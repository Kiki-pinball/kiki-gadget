#include "RootInspectionDetail.h"
#include "../../game_import/images/CardSupport.h"

#include "modules/game_import/package/Package.h"
#include "platform/ImportFile.h"

#include <algorithm>

namespace fs = std::filesystem;

namespace kiki::native::inspect::detail {
namespace {

bool symbolicLinkReparsePoint(const fs::path &path) {
#ifdef _WIN32
    WIN32_FIND_DATAW data{};
    const HANDLE find = FindFirstFileW(path.c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return false;
    FindClose(find);
    return (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 &&
           data.dwReserved0 == IO_REPARSE_TAG_SYMLINK;
#else
    return reparsePoint(path);
#endif
}

}  // namespace

void validateRuntimeLayout(const fs::path &root, RootReport *report) {
    std::error_code failure;
    if (card::supports(report->runtime.platform)) {
        const fs::path connectivity = root / L"connectivity";
        if (fs::is_directory(connectivity, failure) && !inside(root, connectivity))
            issue(report, "path_escapes_root",
                  "The extracted root path connectivity resolves outside the selected root.",
                  "connectivity");
        else if (!fs::is_directory(connectivity, failure))
            issue(report, "missing_required_path",
                  "The extracted root is missing connectivity.", "connectivity");
        for (const std::string name : {"data", "connectivity", "tmp", "var/tmp"}) {
            const fs::path path = root / name;
            // Windows extractor junctions represent internal guest directory links;
            // only actual symbolic links violate the mutable namespace contract.
            if (fs::exists(path, failure) && symbolicLinkReparsePoint(path))
                issue(report, "mutable_namespace_symlink",
                      "The mutable namespace " + name +
                          " must be a real directory, not a symbolic link.", name);
            else if (fs::exists(path, failure) && !fs::is_directory(path, failure))
                issue(report, "invalid_mutable_namespace",
                      "The mutable namespace " + name + " is not a directory.", name);
        }
    }

    if (card::extended(report->runtime.platform) &&
        report->runtime.interpreter.empty())
        issue(report, "missing_interpreter",
              "The game executable does not declare its guest loader.",
              report->runtime.gameBinary);
    if (report->runtime.interpreter.empty()) return;
    std::string normalized = report->runtime.interpreter;
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
    while (!normalized.empty() && normalized.front() == '/') normalized.erase(normalized.begin());
    const fs::path relativeLoader = io::path(wide(normalized)).lexically_normal();
    bool escape = relativeLoader.empty();
    for (const auto &component : relativeLoader)
        if (component == L"..") escape = true;
    if (escape) {
        issue(report, "invalid_interpreter",
              "The game executable declares a loader outside the extracted root.");
        return;
    }
    const fs::path loader = root / relativeLoader;
    report->runtime.loader = relativePath(root, loader);
    if (fs::is_regular_file(loader, failure) && !inside(root, loader))
        issue(report, "path_escapes_root",
              "The guest loader resolves outside the selected root.",
              report->runtime.loader);
    else if (!fs::is_regular_file(loader, failure))
        issue(report, "missing_interpreter",
              "The extracted root is missing the game executable's guest loader.",
              report->runtime.loader);
    else if (!package::elfLoaderMatches(io::name(loader), report->runtime.guestAbi))
        issue(report, "invalid_interpreter",
              "The game executable's guest loader is not a compatible ELF file.",
              report->runtime.loader);
}

}  // namespace kiki::native::inspect::detail
