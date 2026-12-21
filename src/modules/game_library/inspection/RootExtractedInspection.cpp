#include "RootInspectionDetail.h"

#include "modules/game_import/package/Package.h"
#include "modules/game_import/package/SidxIdentity.h"
#include "platform/ImportFile.h"

#include <algorithm>

namespace fs = std::filesystem;

namespace kiki::native::inspect {

using namespace detail;

RootReport detail::inspectExtractedRoot(const std::wstring &path, InspectionDepth depth) {
    RootReport report;
    report.path = path;
    const auto root = io::path(path);
    std::error_code failure;
    for (const std::string name : {"games", "data", "etc/init.d", "games/spk/index"}) {
        const fs::path path = root / name;
        if (fs::is_directory(path, failure) && !inside(root, path))
            issue(&report, "path_escapes_root",
                  "The extracted root path " + name +
                      " resolves outside the selected root.", name);
        else if (!fs::is_directory(path, failure))
            issue(&report, "missing_required_path",
                  "The extracted root is missing " + name + ".", name);
    }

    const fs::path index = root / L"games" / L"spk" / L"index";
    std::vector<std::string> indexes;
    if (directoryInside(root, index)) {
        for (fs::directory_iterator item(index, failure), end;
             !failure && item != end; item.increment(failure)) {
            const std::wstring name = io::name(item->path().filename());
            if (item->is_regular_file(failure) && name.size() > 5 &&
                lower(name.substr(name.size() - 5)) == L".sidx") {
                if (inside(root, item->path())) indexes.push_back(utf8(name));
                else issue(&report, "path_escapes_root",
                           "The game identity file resolves outside the selected root.",
                           relativePath(root, item->path()));
            }
        }
    }
    package::SidxHeader manifest;
    std::vector<package::SidxRecord> records;
    bool validManifest = false;
    std::string name, reason;
    if (!package::selectGameIndex(indexes, &name, &reason)) {
        issue(&report, indexes.empty() ? "missing_sidx" : "multiple_sidx",
              reason, "games/spk/index");
    } else {
        std::vector<std::uint8_t> bytes;
        std::wstring parseError;
        const std::string sidxPath = "games/spk/index/" + name;
        package::SidxIdentity resolved;
        if (!package::readBoundedFile(io::name(index / io::path(wide(name))),
                                      kMaximumSidxBytes, &bytes, &parseError) ||
            !package::parseSidx(bytes, &manifest,
                                depth == InspectionDepth::Full ? &records : nullptr, &parseError) ||
            !(resolved = package::resolveSidxIdentity(name, manifest, &reason)).valid ||
            (depth == InspectionDepth::Full && manifest.count != records.size())) {
            issue(&report, "invalid_sidx",
                  !parseError.empty() ? utf8(parseError) :
                  reason.empty() ? "The package index header is inconsistent." : reason, sidxPath);
        } else {
            validManifest = true;
            report.identity.gameId = resolved.gameId;
            report.identity.version = resolved.version;
            report.identity.versionSlug = resolved.versionSlug;
            report.identity.sidx = sidxPath;
            if (depth == InspectionDepth::Full && indexes.size() == 2) {
                const auto &alias = indexes.front() == name ? indexes.back() : indexes.front();
                std::vector<std::uint8_t> other;
                if (!package::readBoundedFile(io::name(index / io::path(wide(alias))),
                                              kMaximumSidxBytes, &other, &parseError) || bytes != other)
                    issue(&report, "multiple_sidx", "The game index and its alias differ.", sidxPath);
            }
        }
    }

    std::vector<GameCandidate> games = gameCandidates(root, &report, depth == InspectionDepth::Full);
    if (games.empty()) {
        issue(&report, "missing_game",
              "No games/game or games/<title>/game executable was found.", "games");
    } else if (games.size() > 1) {
        issue(&report, "multiple_games",
              "More than one supported game executable was found under games.", "games");
    } else {
        const GameCandidate &game = games.front();
        report.identity.titleDirectory =
            game.title.empty() && validManifest ? manifest.name : game.title;
        report.runtime.gameBinary = relativePath(root, game.path);
        package::ElfIdentity elf;
        package::FileDigests digests;
        std::wstring elfError;
        const bool digest = depth == InspectionDepth::Full;
        if (!package::inspectElfFile(io::name(game.path), &elf,
                                     digest ? &digests : nullptr, &elfError)) {
            issue(&report, "unsupported_game_binary", utf8(elfError),
                  report.runtime.gameBinary);
        } else {
            report.runtime.platform = elf.platform;
            report.runtime.guestAbi = elf.guestAbi;
            report.runtime.interpreter = elf.interpreter;
            if (digest) {
                report.runtime.gameSha256 = digests.sha256;
                report.digested = true;
            }
            if (validManifest && !game.title.empty() && manifest.name != game.title)
                issue(&report, "sidx_game_mismatch",
                      "The package header does not name the extracted game directory.",
                      report.identity.sidx);
            if (validManifest && digest) {
                const std::string expected = manifest.name + "/game";
                std::vector<const package::SidxRecord *> matches;
                for (const auto &record : records) {
                    std::string path = record.path;
                    while (!path.empty() && (path.front() == '/' || path.front() == '\\'))
                        path.erase(path.begin());
                    std::replace(path.begin(), path.end(), '\\', '/');
                    if (path == expected) matches.push_back(&record);
                }
                if (matches.size() != 1)
                    issue(&report, "missing_sidx_game_record",
                          "The package index does not contain exactly one game executable record.",
                          report.identity.sidx);
                else if (matches[0]->size != digests.size || matches[0]->md5 != digests.md5)
                    issue(&report, "sidx_game_checksum_mismatch",
                          "The extracted game executable does not match its package size and checksum.",
                          report.runtime.gameBinary);
            }
        }
    }

    validateRuntimeLayout(root, &report);
    if (report.issues.empty()) {
        report.layoutStatus = "complete";
        return report;
    }
    if (emptyIdentity(report.identity) && emptyRuntime(report.runtime))
        recognizeWrapper(root, &report);
    if (emptyIdentity(report.identity) && emptyRuntime(report.runtime) &&
        report.kind == "merged") {
        report.kind = "unrecognized";
        report.layoutStatus = "unrecognized";
    }
    return report;
}

}  // namespace kiki::native::inspect
