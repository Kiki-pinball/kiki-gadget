#include "platform/ImportFile.h"
#include "../../game_import/images/CardSupport.h"
#include "RootInspectionDetail.h"
#include "VpmuReleases.h"

#include "modules/game_import/archive/rom_set/RomSet.h"
#include "modules/game_import/package/Package.h"
#include "modules/game_import/package/SidxIdentity.h"
#include <algorithm>

namespace kiki::native::inspect::detail {
namespace {

constexpr char kIndexPrefix[] = "root/games/spk/index/";
constexpr std::size_t kElfHeadBytes = 64 * 1024;

}  // namespace

// Read the internal game metadata directly, even when the ZIP has been renamed.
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

    std::vector<rom_set::MemberInfo> members;
    if (!rom_set::listRomSet(path, &members, &error)) {
        issue(&report, "invalid_rom_set", utf8(error));
        return report;
    }
    std::vector<std::string> indexes;
    for (const auto &member : members) {
        if (member.symlink || member.name.rfind(kIndexPrefix, 0) != 0) continue;
        const std::string name = member.name.substr(sizeof(kIndexPrefix) - 1);
        if (name.find('/') != std::string::npos || name.size() <= 5 ||
            utf8(lower(wide(name.substr(name.size() - 5)))) != ".sidx")
            continue;
        indexes.push_back(name);
    }
    // A damaged Kiki set must never be reclassified as a compact set.
    const auto compact = !set.selfContained && indexes.empty() &&
        std::none_of(members.begin(), members.end(), [](const auto &m) {
            return m.symlink || m.name == rom_set::kReceiptName ||
                   m.name.rfind("root/games/", 0) == 0 ||
                   m.name.rfind("root/mnt/", 0) == 0 ||
                   m.name.rfind("root/data/", 0) == 0 ||
                   m.name.rfind("root/connectivity/", 0) == 0 ||
                   m.name.rfind("root/tmp/", 0) == 0 || m.name.rfind("root/var/", 0) == 0;
        });
    if (!set.selfContained && !compact)
        issue(&report, "rom_set_without_stern_root", "The Kiki ROM set is missing system folders.");
    package::SidxHeader manifest;
    std::vector<package::SidxRecord> records;
    bool validManifest = false;
    std::string indexName, reason;
    if (compact) {
        const auto game = std::find_if(members.begin(), members.end(),
            [](const auto &m) { return m.name == "game"; });
        for (const auto &release : vpmuReleases) {
            if (game == members.end() || game->bytes != release.bytes || game->crc != release.crc) continue;
            report.vpmu = true;
            report.identity.gameId = release.profileGame;
            report.identity.titleDirectory = release.directory;
            report.identity.version = release.version;
            break;
        }
        if (!report.vpmu)
            issue(&report, "unknown_vpmu", "Unrecognized SPIKE 2 game. Select a supported VPMU ZIP or the original Stern image.");
        for (const auto *file : {"image.bin", "boot/zImage", "root/lib/ld-linux.so.3",
                                 "root/lib/libc.so.6", "root/usr/local/spike/VERSION.txt"}) {
            if (std::none_of(members.begin(), members.end(), [&](const auto &m) {
                    return m.name == file && m.bytes;
                }))
                issue(&report, "incomplete_vpmu", "The VPMU set is missing a required file.", file);
        }
    } else if (!package::selectGameIndex(indexes, &indexName, &reason)) {
        issue(&report, indexes.empty() ? "missing_sidx" : "multiple_sidx", reason, kIndexPrefix);
    } else {
        const std::string sidxPath = kIndexPrefix + indexName;
        std::vector<std::uint8_t> bytes;
        std::uint64_t sidxBytes = 0;
        package::SidxIdentity resolved;
        std::wstring parseError;
        if (!rom_set::readRomSetMember(path, sidxPath, kMaximumSidxBytes, &bytes, &sidxBytes, &parseError) ||
            sidxBytes > kMaximumSidxBytes ||
            !package::parseSidx(bytes, &manifest,
                                depth == InspectionDepth::Full ? &records : nullptr, &parseError) ||
            !(resolved = package::resolveSidxIdentity(indexName, manifest, &reason)).valid ||
            (depth == InspectionDepth::Full && manifest.count != records.size())) {
            issue(&report, "invalid_sidx",
                  !parseError.empty() ? utf8(parseError) :
                  reason.empty() ? "The package index header is inconsistent." : reason,
                  sidxPath);
        } else {
            validManifest = true;
            report.identity.gameId = resolved.gameId;
            report.identity.version = resolved.version;
            report.identity.versionSlug = resolved.versionSlug;
            report.identity.sidx = sidxPath;
            report.identity.titleDirectory = manifest.name;
        }
    }

    report.runtime.gameBinary = "game";
    std::vector<std::uint8_t> head;
    std::uint64_t gameBytes = 0;
    package::ElfIdentity elf;
    std::wstring elfError;
    if (!rom_set::readRomSetMember(path, "game", kElfHeadBytes, &head, &gameBytes, &elfError) ||
        !package::inspectElfHead(head, gameBytes, &elf, &elfError, package::ElfSource::Prepared)) {
        issue(&report, "unsupported_game_binary", utf8(elfError), "game");
    } else {
        report.runtime.platform = elf.platform;
        report.runtime.guestAbi = elf.guestAbi;
        report.runtime.interpreter = elf.interpreter;
        if (elf.platform != "spike2" && (compact || !card::extendedAbi(elf.guestAbi)))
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
    if (depth == InspectionDepth::Full && report.issues.empty()) {
        package::FileDigests digests;
        std::wstring hashError;
        if (!package::hashFileRange(path, set.gameOffset, set.gameBytes, &digests, &hashError)) {
            issue(&report, "unsupported_game_binary", utf8(hashError), "game");
        } else {
            report.runtime.gameSha256 = digests.sha256;
            report.digested = true;
            if (report.vpmu) {
                report.layoutStatus = "complete";
                return report;
            }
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
