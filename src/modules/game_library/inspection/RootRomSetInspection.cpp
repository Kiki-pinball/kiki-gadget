#include "platform/ImportFile.h"
#include "../../game_import/images/CardSupport.h"
#include "RootInspectionDetail.h"
#include "CompactRomIdentity.h"

#include "modules/game_import/archive/rom_set/RomSet.h"
#include "modules/game_import/package/Package.h"
#include "modules/game_import/package/SidxIdentity.h"
#include <algorithm>

namespace kiki::native::inspect::detail {
namespace {

constexpr char kIndexPrefix[] = "root/games/spk/index/";
constexpr std::size_t kElfHeadBytes = 64 * 1024;

}  // namespace

RootReport inspectRomSetRoot(const std::wstring &path, InspectionDepth depth) {
    RootReport report;
    report.path = path;
    report.kind = "rom_set";
    rom_set::SetInspection set;
    std::wstring error;
    if (!rom_set::inspectRomSet(path, &set, &error)) {
        report.kind = "unrecognized";
        report.layoutStatus = "unrecognized";
        issue(&report, "invalid_rom_set", utf8(error));
        return report;
    }

    report.runtime.gameBinary = "game";
    io::File file;
    std::vector<std::uint8_t> head(static_cast<std::size_t>(
        std::min<std::uint64_t>(set.gameBytes, kElfHeadBytes)));
    package::ElfIdentity elf;
    std::wstring elfError;
    if (!file.open(path) || !file.read(set.gameOffset, head.data(), head.size()) ||
        !package::inspectElfHead(head, set.gameBytes, &elf, &elfError, package::ElfSource::Prepared)) {
        issue(&report, "unsupported_game_binary", elfError.empty() ? "Cannot read game." : utf8(elfError), "game");
        return report;
    }
    report.runtime.platform = elf.platform;
    report.runtime.guestAbi = elf.guestAbi;
    report.runtime.interpreter = elf.interpreter;
    const bool spike2 = elf.platform == "spike2";
    const bool full = !spike2 && depth == InspectionDepth::Full;
    report.vpmu = spike2 && !set.selfContained && set.indexes.empty();
    if (report.vpmu && (!set.kernel || !set.loader))
        issue(&report, "incomplete_vpmu", "The SPIKE 2 ZIP needs its kernel and loader.",
              set.kernel ? "root/lib/ld-linux.so.3" : "boot/zImage");
    if (!spike2 && !set.selfContained)
        issue(&report, "rom_set_without_stern_root", "The ROM set is missing system folders.");

    // The index is a useful name hint for old installations. SPIKE 2 does
    // not need its checksums or a particular release to be playable.
    package::SidxHeader manifest;
    std::vector<package::SidxRecord> records;
    bool validManifest = false;
    std::string indexName, reason;
    package::SidxIdentity resolved;
    if (!package::selectGameIndex(set.indexes, &indexName, &reason)) {
        if (!spike2)
            issue(&report, set.indexes.empty() ? "missing_sidx" : "multiple_sidx", reason, kIndexPrefix);
    } else if (spike2 &&
               (resolved = package::versionedIndexHint(indexName, &report.identity.titleDirectory)).valid) {
        validManifest = true;
    } else {
        const std::string sidxPath = kIndexPrefix + indexName;
        std::vector<std::uint8_t> bytes;
        std::uint64_t sidxBytes = 0;
        std::wstring parseError;
        if (!rom_set::readRomSetMember(path, sidxPath, kMaximumSidxBytes, &bytes, &sidxBytes, &parseError) ||
            sidxBytes > kMaximumSidxBytes ||
            !package::parseSidx(bytes, &manifest,
                                full ? &records : nullptr, &parseError) ||
            !(resolved = package::resolveSidxIdentity(indexName, manifest, &reason)).valid ||
            (full && manifest.count != records.size())) {
            if (!spike2) issue(&report, "invalid_sidx",
                  !parseError.empty() ? utf8(parseError) :
                  reason.empty() ? "The package index header is inconsistent." : reason,
                  sidxPath);
        } else {
            validManifest = true;
            report.identity.titleDirectory = manifest.name;
        }
    }
    if (validManifest) {
        report.identity.gameId = resolved.gameId;
        report.identity.version = resolved.version;
        report.identity.versionSlug = resolved.versionSlug;
        report.identity.sidx = kIndexPrefix + indexName;
    }

    if (spike2) {
        if (!validManifest) {
            rom_set::SetName name;
            if (compactIdentity(path, file, set, &name)) {
                report.identity.gameId = name.profileGame;
                report.identity.titleDirectory = name.gameDirectory;
                report.identity.version = name.version;
            }
        }
    } else {
        if (!card::extendedAbi(elf.guestAbi))
            issue(&report, "unsupported_rom_set_platform",
                  "This executable does not support ROM set installation.", "game");
        if (card::extendedAbi(elf.guestAbi)) {
            report.runtime.loader = "root" + elf.interpreter;
            package::ElfIdentity loader;
            std::vector<std::uint8_t> loaderHead;
            std::uint64_t loaderBytes = 0;
            if (elf.interpreter.empty() || elf.interpreter.front() != '/' ||
                !rom_set::readRomSetMember(path, report.runtime.loader, kElfHeadBytes, &loaderHead,
                                           &loaderBytes, &elfError, true)) {
                issue(&report, "missing_interpreter", "The ROM set is missing its guest loader.",
                      report.runtime.loader);
            } else if (!package::inspectElfHead(loaderHead, loaderBytes, &loader, &elfError, package::ElfSource::Prepared) ||
                       loader.guestAbi != elf.guestAbi || loaderHead[16] != 3 || loaderHead[17] != 0) {
                issue(&report, "invalid_interpreter", "The ROM set needs a matching ELF loader.",
                      report.runtime.loader);
            }
        }
    }
    if (full && report.issues.empty()) {
        package::FileDigests digests;
        std::wstring hashError;
        if (!package::hashFileRange(path, set.gameOffset, set.gameBytes, &digests, &hashError)) {
            issue(&report, "unsupported_game_binary", utf8(hashError), "game");
        } else {
            report.runtime.gameSha256 = digests.sha256;
            report.digested = true;
            const std::string expected = manifest.name + "/game";
            std::vector<const package::SidxRecord *> matches;
            for (const auto &record : records) {
                std::string recordPath = record.path;
                while (!recordPath.empty() && (recordPath.front() == '/' || recordPath.front() == '\\'))
                    recordPath.erase(recordPath.begin());
                std::replace(recordPath.begin(), recordPath.end(), '\\', '/');
                if (recordPath == expected) matches.push_back(&record);
            }
            if (validManifest && matches.size() != 1)
                issue(&report, "missing_sidx_game_record",
                      "The package index does not contain exactly one game executable record.",
                      report.identity.sidx);
            else if (validManifest && (matches[0]->size != digests.size || matches[0]->md5 != digests.md5))
                issue(&report, "sidx_game_checksum_mismatch",
                      "The set's game executable does not match its package size and checksum.", "game");
        }
    }
    if (report.issues.empty()) report.layoutStatus = "complete";
    return report;
}

}  // namespace kiki::native::inspect::detail
