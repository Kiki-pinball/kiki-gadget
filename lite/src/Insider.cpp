#include "Insider.h"
#include "RomPlayer.h"
#include "Strings.h"
#include "modules/diagnostics/ic_player/IcPlayerIdentity.h"
#include "modules/runtime/launch/RomLaunch.h"

namespace kiki::lite::ui {
using namespace native;
using json::Value;
namespace {
bool validPort(const std::string &port) {
    return port.empty() || (port.starts_with("COM") && port.size() >= 4 && port.size() <= 6 &&
        port[3] != '0' && port.find_first_not_of("0123456789",3) == std::string::npos);
}
}

bool Insider::load(const fs::path &file, std::wstring &error) {
    Value doc;
    *this = {};
    if (!readSettings(file,doc)) { error = strings::icReadError; return false; }
    const auto *section = doc.find("insiderConnected");
    if (!section) return true;
    const auto *option = section->find("enabled");
    scanner = achievements::text(*section,"scanner");
    if (!validPort(scanner)) { error = strings::icPortError; return false; }
    if (!ic::recovery::loadPortable(doc,store,&error)) return false;
    enabled = option && option->boolean();
    original = json::encode(*section);
    return true;
}

bool Insider::save(const fs::path &file, std::wstring &error) {
    Value doc;
    if (!readSettings(file,doc)) { error = strings::icReadError; return false; }
    const auto *current = doc.find("insiderConnected");
    if ((current ? json::encode(*current) : std::string()) != original) {
        error = strings::icChanged; return false;
    }
    if (!validPort(scanner)) { error = strings::icPortError; return false; }
    auto section = current ? current->object() : Value::Object{};
    const auto data = store.document();
    for (const auto &[key,value] : data.object()) section[key] = value;
    section["enabled"] = Value(enabled);
    section["scanner"] = Value(scanner);
    auto root = doc.object();
    root["insiderConnected"] = Value(section);
    ic::PlayerStore checked;
    if (!ic::recovery::loadPortable(Value(root),checked,&error)) return false;
    if (!writeSettings(file,std::move(root))) { error = strings::icSaveError; return false; }
    original = json::encode(Value(std::move(section)));
    return true;
}

bool Insider::edit(std::string &id, std::string name, const std::string &initials,
                   const std::string &avatar, const std::string &color, std::wstring &error) {
    name.erase(0,name.find_first_not_of(" \t"));
    name.erase(name.find_last_not_of(" \t")+1);
    if (name.empty() || name.size() >= 128 || name.find_first_of("\r\n\0",0,3) != std::string::npos) {
        error = strings::icNameError; return false;
    }
    ic::Player draft;
    if (!ic::setPlayerInitials(&draft,initials)) { error = strings::icInitialsError; return false; }
    if (!color.empty() && !detail::insiderColorIsHex(color)) { error = strings::icColorError; return false; }
    auto *player = store.find(id);
    if (id.empty()) {
        ic::LocalIdentity identity;
        if (!ic::generateLocalIdentity(&identity,&error)) return false;
        id = "lite-" + identity.userUuid;
        player = &store.add(id,name);
        player->setText("user_uuid",identity.userUuid);
        player->setText("code",identity.loginCode);
        player->setText("background_color_rgb",color);
        if (store.players().size() == 1) enabled = true;
    }
    if (!player) { error = strings::icChanged; return false; }
    ic::setPlayerInitials(player,initials);
    ic::updateEditableProfile(player,std::move(name),avatar);
    return true;
}

bool Insider::prepare(LaunchSettings &launch, const fs::path &assets, ic::Identity &identity,
                      std::wstring &error) const {
    identity = {};
    launch.runtimeOptions = rom_launch::setRuntimeOption(launch.runtimeOptions,
        rom_launch::RuntimeOption::InsiderConnected,enabled);
    if (!enabled) return true;
    if (const auto *player = store.activePlayer()) identity = ic::identityOf(*player);
    const auto module = GetModuleHandleW(nullptr);
    achievements::Library library;
    library.useBundledCatalogues();
    library.setDataRoot(assets);
    if (!library.initialize({},module,&error) ||
        !detail::prepareGameStateForLaunch(launch.sysrootPath,launch.statePath,launch.profileId,&error) ||
        !library.provisionForGame(launch.profileId,launch.statePath,&error) ||
        !detail::provisionInsiderAvatars(module,launch.statePath,nullptr,&error,assets)) return false;
    // A pre-existing full Gadget player_store.conf remains authoritative.
    return detail::writeInsiderPlayerProfile(launch.statePath,identity.uuid,identity.name,
                                              identity.avatar,identity.color,&error);
}

bool InsiderPanel::open(const fs::path &file, const fs::path &tables, const std::vector<Table> &games,
                         std::size_t selection, std::wstring &error) {
    if (!profiles.load(file,error)) return false;
    if (!profiles.store.find(selected)) selected = profiles.store.activePlayerId();
    const auto *player = profiles.store.find(selected);
    const auto module = GetModuleHandleW(nullptr);
    cache = tables.empty() ? fs::path{} : tables/"kiki";
    library.useBundledCatalogues();
    // No artwork downloads before a Tables folder is selected. Keep Gadget's
    // per-user artwork cache out of a portable session.
    const auto root = cache.empty() ? file.parent_path() : cache;
    library.setDataRoot(root);
    avatars.clear();
    if (!library.initialize({},module,&error) ||
        !detail::availableInsiderAvatars(module,root.wstring(),{},&avatars,&error)) return false;
    if (titles.empty()) {
        std::vector<std::pair<std::string,std::string>> names;
        for (const auto &id : library.profiles(&error)) {
            achievements::Catalogue item;
            if (!library.load(id,&item,&error)) return false;
            names.emplace_back(achievements::text(item.document,"game_name"),id);
        }
        std::sort(names.begin(),names.end());
        titles.swap(names);
    }
    if (titles.empty()) { error = strings::icCatalogError; return false; }
    if (family.empty() && selection < games.size())
        family = achievements::achievementGameFamily(games[selection].gameId());
    if (std::none_of(titles.begin(),titles.end(),[&](const auto &item){return item.second==family;}))
        family = titles.front().second;
    if (game.gameId != family && !library.load(family,&game,&error)) return false;
    achievements::ViewerContext context;
    for (const auto &item : games) {
        if (achievements::achievementGameFamily(item.gameId()) != family) continue;
        LaunchSettings launch;
        if (prepareTest(item,{},launch)) context.games.push_back({launch.profileId,launch.statePath});
    }
    progress = {};
    progress.read(context,game,player ? ic::identityOf(*player).uuid : "",nullptr,nullptr);
    return true;
}

bool InsiderPanel::earned(const Value &entry) const {
    const auto found = progress.awards.find(achievements::text(entry,"key"));
    return found != progress.awards.end() && found->second.earned;
}
std::vector<int> InsiderPanel::visible() const {
    std::vector<int> result;
    const auto &entries = game.document.find("achievements")->array();
    for (std::size_t i=0; i<entries.size(); ++i)
        if (!filter || (filter==1) == earned(entries[i])) result.push_back(static_cast<int>(i));
    return result;
}
} // namespace kiki::lite::ui
