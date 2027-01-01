#include "RomPlayer.h"
#include <kiki/kiki_save_paths.h>
#include "modules/game_import/images/CardSupport.h"
#include "platform/ImportFile.h"
#include "modules/game_import/archive/rom_set/RomSet.h"
#include "modules/game_library/inspection/RootInspectionDetail.h"
#include "modules/game_import/package/SidxIdentity.h"
#include "modules/runtime/launch/LaunchSettings.h"

namespace kiki::lite::ui {
using namespace native;
bool prepareTest(const Table &game, const fs::path &plugins, LaunchSettings &launch) {
    auto platform = game.platform;
    auto name = game.stateName;
    if (platform.empty()) {
        // Old Lite entries saved only a ZIP and profile. New entries already
        // have the launch information from preparation or Add Game.
        const auto root = inspect::detail::inspectRomSetRoot(io::name(game.rom),inspect::InspectionDepth::Identity);
        const auto slash = game.profile.find('/');
        if (root.layoutStatus != "complete" || root.identity.gameId.empty() ||
            root.runtime.gameBinary != "game" || slash == 0 || slash == std::string::npos ||
            (root.runtime.platform != "spike2" &&
             !package::dottedVersionsMatch(game.profile.substr(slash+1),root.identity.version)) ||
            game.gameId().find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789") != std::string::npos)
            return false;
        name = root.identity.gameId + "-" + root.identity.version;
        if (name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789.-") !=
            std::string::npos) return false;
        std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return std::tolower(c);});
        platform = root.runtime.platform;
    } else if (!validLaunchInfo(game)) return false;
    launch.sysrootPath = io::name(game.rom);
    launch.gamePath = game.binary.empty() ? launch.sysrootPath : io::name(game.rom / io::path(wide(game.binary)));
    try {
        const auto save = kiki::saves::tableRoot(game.folder) / name;
        kiki::saves::importTable(game.folder, save);
        kiki::saves::carryForward(save);
        launch.statePath = io::name(save);
    } catch (const std::exception &) { return false; }
    launch.profileId = wide(game.profile);
    launch.spike2RomSet = game.binary.empty() && platform == "spike2";
    if (!kiki::native::card::supports(platform)) return false;
    launch.runtimePath = io::name(plugins / "kiki" / runtimeLibrary);
    return true;
}

} // namespace kiki::lite::ui
