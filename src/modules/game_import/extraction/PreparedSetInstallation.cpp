#include "RomSetStage.h"
#include "../images/CardSupport.h"
#include "../package/Package.h"

#include "../archive/rom_set/RomSet.h"
#include "../package/SidxIdentity.h"
#include "../../game_library/inspection/RootInspectionDetail.h"

#include <algorithm>
#include <vector>

namespace kiki::native::rom_set_install {
namespace stage {
bool identifySet(const std::wstring &path, Result *identity, std::wstring *error) {
    *identity = {};
    const auto report = inspect::detail::inspectRomSetRoot(path, inspect::InspectionDepth::Identity);
    if (report.kind != "rom_set" || report.layoutStatus != "complete") {
        setError(error, inspect::importProblem(report));
        return false;
    }
    identity->vpmu = report.vpmu;
    identity->gameId = report.identity.gameId;
    identity->gameDirectory = report.identity.titleDirectory;
    identity->version = report.identity.version;
    identity->platform = report.runtime.platform;
    // Keep a compact ZIP's filename. For a new conversion keep a player's
    // edition suffix, but use the profile ID even for a directory alias.
    rom_set::SetName named;
    if (report.vpmu) {
        identity->setName = utf8(io::name(io::path(path).stem()));
    } else if (report.runtime.platform == "spike2" && rom_set::recognizeSetPath(path, &named) &&
               named.gameDirectory == identity->gameDirectory && named.version == identity->version) {
        const auto stem = utf8(io::name(io::path(path).stem()));
        identity->setName = named.profileGame + "-" + named.version + stem.substr(named.set.size());
    }
    return true;
}

bool chooseName(Result *game, const std::wstring &directory,
                const SetNameResolver &resolver, std::wstring *error) {
    // Only new installs reach this step. Use the same save ID on every host.
    if (game->platform == "spike2")
        game->gameId = rom_set::spike2ProfileGame(game->gameDirectory, game->gameId);
    if (resolver) {
        if (!resolver(*game, &game->setName, error)) return false;
    } else if (game->setName.empty() && !rom_set::installationName(
                   game->gameDirectory, game->gameId, game->version, &game->setName)) {
        setError(error, L"Invalid ROM set name.");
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

bool verifyAndPublish(const std::wstring &staged, Result &game,
                      const extract::ProgressCallback &progress,
                      std::wstring *error, const SetChecks &checks) {
    const auto fail = [&](const std::wstring &why) { setError(error, why); return false; };
    if (checks.full) {
        const auto checked = inspect::detail::inspectRomSetRoot(staged, inspect::InspectionDepth::Full);
        if (checked.layoutStatus != "complete" || !checked.digested)
            return fail(inspect::importProblem(checked));
        const bool legacy = checks.legacy;
        if (legacy) game.platform = checked.runtime.platform;
        if (((legacy || checks.member) && !card::extendedAbi(checked.runtime.guestAbi)) ||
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
    if (progress && !progress({99, L"Finishing installation", wide(game.setName)}))
        return fail(L"ROM set installation was cancelled.");
    if (!io::publishNew(io::path(staged), io::path(game.setPath)))
        return fail(L"Cannot publish the ROM set. The destination may already exist.");
    if (progress) progress({100, L"ROM set complete", wide(game.setName)});
    return true;
}
}  // namespace stage

bool installPreparedSet(const std::wstring &source, const std::wstring &defaultDirectory,
                        Result *result, std::wstring *error,
                        const extract::ProgressCallback &progress,
                        const SetNameResolver &resolveName, const std::wstring &tableDirectory) {
    auto imagesDirectory = defaultDirectory;
    using namespace stage;
    if (result) *result = {};
    if (error) error->clear();
    const auto report = [&](unsigned percent, const wchar_t *phase) {
        if (!progress || progress({percent, phase, {}})) return true;
        setError(error, L"ROM set installation was cancelled.");
        return false;
    };
    if (!report(0, L"Checking the ROM set")) return false;
    Result game;
    if (!identifySet(source, &game, error)) return false;
    const auto installed = [&]() {
        if (progress) progress({100, L"ROM set complete", wide(game.setName)});
        if (result) *result = std::move(game);
        return true;
    };
    std::error_code ec;
    const auto inputPath = io::path(source);
    const auto inPlace = [&] {
        return game.platform == "spike2" && !resolveName &&
            fs::equivalent(inputPath.parent_path(), io::path(imagesDirectory), ec);
    };
    bool existing = inPlace();
    if (!existing && !tableDirectory.empty()) {
        if (!selectTableFolder(tableDirectory, game, imagesDirectory, error)) return false;
        existing = inPlace();
    }
    if (existing) {
        game.setPath = source;
        game.setName = utf8(io::name(inputPath.stem()));
        return installed();
    }
    if (!chooseName(&game, imagesDirectory, resolveName, error)) return false;
    if (game.platform == "spike2" && !game.vpmu) {
        if (!rom_set::writeCompactSet(source, game.setPath,
                [&](std::uint64_t done, std::uint64_t total) {
                    return report(static_cast<unsigned>(total ? done * 99 / total : 0),
                                  L"Writing the SPIKE 2 ROM set");
                }, error)) return false;
        game.vpmu = true;
        return installed();
    }
    VerificationDirectory folder;
    if (game.vpmu) {
        if (!report(1, L"Installing the ROM set")) return false;
        // On the same volume a hard link needs no second copy of the assets.
        if (fs::is_regular_file(fs::symlink_status(inputPath, ec))) {
            fs::create_hard_link(inputPath, io::path(game.setPath), ec);
            if (!ec) return installed();
        }
    } else if (!folder.reserve(io::path(imagesDirectory), error)) return false;
    TemporaryImage staged;
    const auto copy = game.vpmu ? io::path(game.setPath + L".kiki-partial")
                                : folder.path / "set.kiki-verifying";
    {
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
            if (!report(static_cast<unsigned>(at * (game.vpmu ? 99 : 50) / input.size()), L"Copying the ROM set")) return false;
        }
        if (!output.flush()) {
            setError(error, L"Cannot finish copying the ROM set: " + io::lastError());
            return false;
        }
    }
    if (game.vpmu) {
        if (!report(99, L"Finishing installation")) return false;
        if (!io::publishNew(copy, io::path(game.setPath))) {
            setError(error, L"Cannot publish the ROM set. The destination may already exist.");
            return false;
        }
        staged.path.clear();
        return installed();
    }
    if (!rom_set::verifyRomSet(staged.path, error, [&](std::uint64_t done, std::uint64_t total) {
            return report(50u + static_cast<unsigned>(total ? done * 47 / total : 0), L"Verifying the ROM set");
        })) return false;
    if (!verifyAndPublish(staged.path, game, progress, error)) return false;
    staged.path.clear();
    if (result) *result = std::move(game);
    return true;
}
}  // namespace kiki::native::rom_set_install
