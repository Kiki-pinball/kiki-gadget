#include "RootInspectionDetail.h"

#include "modules/game_import/package/Package.h"
#include "platform/ImportFile.h"

#include <algorithm>

namespace fs = std::filesystem;

namespace kiki::native::inspect::detail {

std::vector<GameCandidate> gameCandidates(const fs::path &root,
                                          RootReport *report, bool hashes) {
    std::vector<GameCandidate> result;
    const fs::path games = root / L"games";
    if (!directoryInside(root, games)) return result;
    if (regularInside(root, games / L"game")) result.push_back({{}, games / L"game"});
    std::error_code failure;
    for (fs::directory_iterator item(games, failure), end;
         !failure && item != end; item.increment(failure)) {
        const std::wstring name = io::name(item->path().filename());
        if (name == L"data" || name == L"lost+found" || name == L"spk") continue;
        const fs::path game = item->path() / L"game";
        if (!inside(root, item->path()) ||
            (fs::exists(game, failure) && !inside(root, game))) {
            issue(report, "path_escapes_root",
                  "The game executable resolves outside the selected root.",
                  relativePath(root, game));
            continue;
        }
        if (fs::is_directory(item->path(), failure) &&
            fs::is_regular_file(game, failure))
            result.push_back({utf8(name), game});
    }
    if (failure)
        issue(report, "inspection_unavailable",
              "The games directory could not be inspected: " + failure.message(),
              "games");
    if (result.size() == 2) {
        auto flat = std::find_if(result.begin(), result.end(),
                                 [](const auto &entry) { return entry.title.empty(); });
        auto named = std::find_if(result.begin(), result.end(),
                                  [](const auto &entry) { return !entry.title.empty(); });
        if (flat != result.end() && named != result.end()) {
            package::FileDigests left, right;
            if ((!hashes && fs::file_size(flat->path) == fs::file_size(named->path)) || (hashes && package::hashFile(io::name(flat->path), &left, nullptr) &&
                package::hashFile(io::name(named->path), &right, nullptr) &&
                left.size == right.size && left.sha256 == right.sha256)) {
                GameCandidate keep = *named;
                result = {std::move(keep)};
            }
        }
    }
    return result;
}

void recognizeWrapper(const fs::path &root, RootReport *report) {
    std::error_code failure;
    std::vector<fs::path> children;
    for (fs::directory_iterator item(root, failure), end;
         !failure && item != end; item.increment(failure))
        if (inside(root, item->path()) &&
            fs::is_directory(item->path() / L"games", failure) &&
            fs::is_directory(item->path() / L"etc" / L"init.d", failure))
            children.push_back(item->path());
    if (children.size() == 1) {
        report->kind = "nested";
        report->candidateRoot = absolute(io::name(children[0]));
        report->issues.clear();
        issue(report, "nested_root",
              "The extracted root is nested one directory below the selected folder.",
              relativePath(root, children[0]));
        return;
    }
    const fs::path rootfs = root / L"rootfs";
    if (!directoryInside(root, rootfs) ||
        !fs::is_directory(rootfs / L"etc" / L"init.d", failure)) return;
    std::vector<fs::path> halves;
    for (fs::directory_iterator item(root, failure), end;
         !failure && item != end; item.increment(failure)) {
        if (item->path() == rootfs || !inside(root, item->path()) ||
            !fs::is_directory(item->path(), failure)) continue;
        for (fs::directory_iterator child(item->path(), failure), childEnd;
             !failure && child != childEnd; child.increment(failure))
            if (fs::is_regular_file(child->path() / L"game", failure)) {
                halves.push_back(item->path());
                break;
            }
    }
    if (halves.size() == 1) {
        report->kind = "split";
        report->issues.clear();
        issue(report, "split_extraction",
              "The root filesystem and game partition were extracted separately.",
              relativePath(root, halves[0]));
    }
}

}  // namespace kiki::native::inspect::detail
