#include "RomSetStage.h"
#include "../images/CardSupport.h"
#include "VpmuSupport.h"
#include "../archive/rom_set/VpmuLibraries.h"
#include "../package/Package.h"

#include "../archive/rom_set/RomSet.h"
#include "../archive/zip/ZipDetail.h"
#include "../package/SidxIdentity.h"
#include "../../game_library/inspection/RootInspectionDetail.h"

#include <algorithm>
#include <vector>

namespace kiki::native::rom_set_install {
namespace {
std::string libraryPath(const char *file) {
    return std::string("root/usr/lib/") + file;
}

bool containsLibraries(const std::vector<rom_set::MemberInfo> &members, bool card) {
    for (const auto &lib : rom_set::vpmuLibraries) {
        const auto name = libraryPath(card ? lib.file : lib.name);
        if (std::none_of(members.begin(), members.end(), [&](const auto &m) {
                return m.name == name && !m.symlink && m.bytes == lib.bytes;
            })) return false;
    }
    return true;
}
} // namespace

std::wstring vpmuLibrarySource(const std::wstring &candidate) {
    if (candidate.empty()) return {};
    std::error_code ec;
    for (const auto &path : {candidate, candidate + rom_set::vpmuSuffix}) {
        if (!std::filesystem::is_regular_file(io::path(path), ec)) continue;
        std::vector<rom_set::MemberInfo> members;
        if (rom_set::listRomSet(path, &members, nullptr) &&
            (containsLibraries(members, true) || containsLibraries(members, false))) {
            std::vector<std::uint8_t> bytes;
            const auto &libs = rom_set::vpmuLibraries;
            if (std::all_of(std::begin(libs), std::end(libs), [&](const auto &lib) {
                    return vpmu_support::readLibrary(path, lib, bytes, true);
                })) return path;
        }
    }
    return {};
}

namespace stage {
bool identifySet(const std::wstring &path, Result *identity, std::wstring *error,
                 const std::string &selectedSet) {
    *identity = {};
    const auto report = inspect::detail::inspectRomSetRoot(
        path, inspect::InspectionDepth::Identity, selectedSet);
    identity->needsProfile = report.issues.size() == 1 && report.issues.front().code == "missing_rom_profile";
    if (report.kind != "rom_set" || report.layoutStatus != "complete") {
        setError(error, inspect::importProblem(report));
        return false;
    }
    identity->vpmu = report.vpmu;
    identity->gameId = report.identity.gameId;
    identity->gameDirectory = report.identity.titleDirectory;
    identity->version = report.identity.version;
    identity->platform = report.runtime.platform;
    // Keep distinct edition names. The package index remains authoritative
    // for a full Kiki ZIP, even if somebody renamed it for another machine.
    rom_set::SetName named;
    if (report.vpmu || (report.runtime.platform == "spike2" &&
        rom_set::recognizeSetPath(path, &named) &&
        named.gameDirectory == identity->gameDirectory && named.version == identity->version))
        identity->setName = utf8(io::name(io::path(path).stem()));
    return true;
}

bool chooseName(Result *game, const std::wstring &directory,
                const SetNameResolver &resolver, std::wstring *error) {
    if (resolver) {
        if (!resolver(*game, &game->setName, error)) return false;
    } else if (game->setName.empty() && !rom_set::installationName(
                   game->gameDirectory, game->gameId, game->version, &game->setName)) {
        setError(error, L"No ROM set name is known for " + wide(game->gameDirectory) +
                        L" " + wide(game->version) + L".");
        return false;
    }
    if (game->setName.empty() || game->setName.front() == '.' ||
        game->setName.find_first_of("/\\:*?\"<>|") != std::string::npos ||
        game->setName.find('\0') != std::string::npos || wide(game->setName).empty()) {
        setError(error, L"Invalid ROM set name.");
        return false;
    }
    const auto target = io::path(directory) / io::path(wide(game->setName) + L".zip");
    game->setPath = io::name(target);
    std::error_code ec;
    if (fs::exists(target, ec) || ec) {
        setError(error, L"A ROM set is already installed or inaccessible at " + game->setPath);
        return false;
    }
    return true;
}

// VPMU stores the kernel outside root/ and omits writable directories.
// Keep the large game archive intact. Only the system projection is new.
static bool writeVpmuSystem(const std::wstring &source, const std::wstring &target,
                            const std::wstring &librarySource, const std::string &selectedSet,
                            std::wstring *error) {
    zip::detail::Reader reader;
    std::vector<zip::detail::Member> members;
    rom_set::Writer writer;
    if (!reader.open(source, error) || !zip::detail::readMembers(reader, &members, error) ||
        !writer.create(target, error)) return false;
    for (const auto *name : rom_set::kMutableNamespaces)
        if (!writer.addDirectory(std::string("root/") + name, 0755, 0, error)) return false;
    if (!selectedSet.empty() &&
        !writer.addFile(rom_set::kProfileMember, selectedSet.size(), 0644, 0,
            [&](const auto &sink, std::wstring *) {
                return sink(reinterpret_cast<const std::uint8_t *>(selectedSet.data()), selectedSet.size());
            }, error)) return false;
    // Bound the additional system files independently of the streamed executable.
    std::uint64_t remaining = 128u << 20;
    for (const auto &file : members) {
        const auto &name = file.name;
        if (name.back() == '/' || (name != "game" && name != "boot/zImage" &&
            name.rfind("root/lib/", 0) && name.rfind("root/etc/", 0) && name.rfind("root/usr/", 0))) continue;
        if (file.method || (name != "game" && file.uncompressed > remaining)) {
            setError(error, L"Unexpected VPMU system entry " + wide(name));
            return false;
        }
        if (name != "game") remaining -= file.uncompressed;
        if (!writer.addFile(name == "boot/zImage" ? "root/mnt/boot/zImage" : name,
                file.uncompressed, 0755, 0, [&](const auto &sink, std::wstring *why) {
                    return zip::detail::streamMember(reader, file, sink, why);
                }, error)) return false;
    }
    for (const auto &lib : rom_set::vpmuLibraries) {
        const auto name = libraryPath(lib.name);
        if (writer.hasMember(name)) continue;
        std::vector<std::uint8_t> bytes;
        if (librarySource.empty() || !vpmu_support::readLibrary(librarySource, lib, bytes, true)) {
            setError(error, L"VPMU omits system files Kiki needs. Select a complete Kiki SPIKE 2 ZIP "
                            L"from any compatible title. Missing or incompatible file: " + wide(name));
            return false;
        }
        if (!writer.addFile(name, bytes.size(), 0755, 0, [&](const auto &sink, std::wstring *) {
                return sink(bytes.data(), bytes.size());
            }, error)) return false;
    }
    return writer.finish(error);
}

bool verifyAndPublish(const std::wstring &staged, Result &game,
                      const extract::ProgressCallback &progress,
                      std::wstring *error, const SetChecks &checks, const std::wstring &librarySource) {
    const auto fail = [&](const std::wstring &why) { setError(error, why); return false; };
    std::string base;
    if (checks.full) {
        // The verification path has no meaningful filename. Recheck the format
        // with the source identity. Local mods can differ from Stern's original
        // game digest. Keep full checks for transfers, conversion and other ABIs.
        if (game.vpmu && !rom_set::setNameForGame(game.gameDirectory, game.version, &base))
            return fail(L"Cannot resolve the compact ROM's base game.");
        const bool local = game.platform == "spike2" && !checks.member && !checks.legacy;
        const auto checked = inspect::detail::inspectRomSetRoot(staged,
            local ? inspect::InspectionDepth::Identity : inspect::InspectionDepth::Full, base);
        if (checked.layoutStatus != "complete" || (!local && !checked.digested))
            return fail(inspect::importProblem(checked));
        const bool legacy = checks.legacy;
        if (legacy) game.platform = checked.runtime.platform;
        if (checked.vpmu != game.vpmu || ((legacy || checks.member) && !card::extendedAbi(checked.runtime.guestAbi)) ||
            checked.runtime.platform != game.platform || checked.identity.gameId != game.gameId ||
            checked.identity.titleDirectory != game.gameDirectory ||
            (legacy || checks.member ? !package::dottedVersionsMatch(checked.identity.version, game.version)
                                     : checked.identity.version != game.version) ||
            (legacy && checked.runtime.gameSha256 != checks.legacyGameSha256))
            return fail(L"The executable or package index does not match the requested ROM set.");
    } else {
        rom_set::SetInspection inspection;
        if (!rom_set::inspectRomSet(staged, &inspection, error)) return false;
        if (!inspection.selfContained) return fail(L"The written ROM set does not hold a complete Stern root.");
    }
    if (checks.member) {
        std::vector<std::uint8_t> receipt;
        std::uint64_t size = 0;
        if (!rom_set::readRomSetMember(staged, rom_set::kReceiptName, rom_set::kReceiptBytes,
                                       &receipt, &size, error) || size != rom_set::kReceiptBytes)
            return fail(L"The member receipt is missing or damaged. Download this ROM set again.");
    }
    TemporaryImage system;
    std::wstring destination;
    if (game.vpmu) {
        if (progress && !progress({98, L"Preparing VPMU system files", wide(game.setName)}))
            return fail(L"ROM set installation was cancelled.");
        auto path = staged + rom_set::vpmuSuffix;
        rom_set::SetName named;
        if (rom_set::recognizeSetPath(game.setPath, &named)) {
            if (!base.empty() && named.set != base)
                return fail(L"The destination names a different SPIKE 2 game or version.");
            base.clear();
        }
        if (!writeVpmuSystem(staged, path, librarySource, base, error)) return false;
        system.path.swap(path);
        if (!rom_set::verifyRomSet(system.path, error)) return false;
        destination = game.setPath + rom_set::vpmuSuffix;
    }
    // Last chance to cancel. Once publication starts, finish the pair or
    // remove only the companion we published if the main file cannot move.
    if (progress && !progress({99, L"Finishing installation", wide(game.setName)}))
        return fail(L"ROM set installation was cancelled.");
    if (game.vpmu) {
        if (!io::publishNew(io::path(system.path), io::path(destination)))
            return fail(L"Cannot install the VPMU system files. Check for an existing " + destination);
        system.path.swap(destination);
    }
    if (!io::publishNew(io::path(staged), io::path(game.setPath)))
        return fail(L"Cannot publish the ROM set. The destination may already exist.");
    system.path.clear();
    if (progress) progress({100, L"ROM set complete", wide(game.setName)});
    return true;
}
}  // namespace stage

bool installPreparedSet(const std::wstring &source, const std::wstring &imagesDirectory,
                        Result *result, std::wstring *error,
                        const extract::ProgressCallback &progress,
                        const SetNameResolver &resolveName, const std::wstring &librarySource,
                        AutomaticSupport *support) {
    using namespace stage;
    if (result) *result = {};
    if (error) error->clear();
    unsigned start = 0;
    const auto report = [&](unsigned percent, const wchar_t *phase) {
        if (!progress || progress({start + percent * (100 - start) / 100, phase, {}})) return true;
        setError(error, L"ROM set installation was cancelled.");
        return false;
    };
    if (!report(0, L"Checking the ROM set")) return false;
    Result game;
    if (!identifySet(source, &game, error, support ? support->selectedSet : std::string{}) ||
        !chooseName(&game, imagesDirectory, resolveName, error))
        return false;
    auto libraries = librarySource;
    if (support) support->unavailable = false;
    if (game.vpmu && support && libraries.empty()) {
        if (!report(0, L"Checking VPMU SPIKE 2 system files")) return false;
        libraries = vpmuLibrarySource(source);
        for (const auto &candidate : support->candidates) {
            if (!libraries.empty()) break;
            if (!report(0, L"Checking local SPIKE 2 installations")) return false;
            libraries = vpmuLibrarySource(candidate);
        }
        if (libraries.empty()) {
            const auto cache = vpmu_support::cachePath();
            std::wstring why;
            if (!vpmu_support::acquire(cache, [&](const extract::Progress &p) {
                    return report(p.percent / 3, p.phase.c_str());
                }, why)) {
                support->unavailable = true;
                setError(error, why);
                return false;
            }
            libraries = io::name(cache);
            start = 33;
        }
    }
    VerificationDirectory folder;
    if (!folder.reserve(io::path(imagesDirectory), error)) return false;
    TemporaryImage staged;
    const auto copy = folder.path / "set.kiki-verifying";
    // Hard links survive a rename or removal in either library. A copy
    // preserves the same ZIP layout on other volumes and filesystems.
    std::error_code ec;
    if (game.vpmu && fs::is_regular_file(fs::symlink_status(io::path(source), ec))) {
        fs::create_hard_link(io::path(source), copy, ec);
        if (!ec) staged.path = io::name(copy);
    }
    if (staged.path.empty()) {
        io::File input, output;
        if (!input.open(source) || !checkSpace(imagesDirectory, input.size(), error) ||
            !output.create(io::name(copy))) {
            if (error && error->empty()) *error = L"Cannot copy the ROM set: " + io::lastError();
            return false;
        }
        staged.path = io::name(copy);
        std::vector<std::uint8_t> buffer(1024 * 1024);
        for (std::uint64_t at = 0; at < input.size();) {
            const auto n = static_cast<std::size_t>(std::min<std::uint64_t>(input.size() - at, buffer.size()));
            if (!input.read(at, buffer.data(), n) || !output.write(buffer.data(), n)) {
                setError(error, L"Cannot copy the ROM set: " + io::lastError());
                return false;
            }
            at += n;
            if (!report(static_cast<unsigned>(at * 50 / input.size()), L"Copying the ROM set")) return false;
        }
        if (!output.flush()) {
            setError(error, L"Cannot finish copying the ROM set: " + io::lastError());
            return false;
        }
    }
    if (!rom_set::verifyRomSet(staged.path, error, [&](std::uint64_t done, std::uint64_t total) {
            return report(50u + static_cast<unsigned>(total ? done * 47 / total : 0), L"Verifying the ROM set");
        })) return false;
    if (!verifyAndPublish(staged.path, game, progress, error, {}, libraries)) return false;
    staged.path.clear();
    if (result) *result = std::move(game);
    return true;
}
}  // namespace kiki::native::rom_set_install
