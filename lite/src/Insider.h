#pragma once
#include "Preferences.h"
#include "modules/diagnostics/ic_player/PlayerRecovery.h"
#include "modules/launchpad/achievements/AchievementProgress.h"
#include "modules/runtime/host/RuntimeHostDetail.h"

namespace kiki::lite::ui {
struct Insider {
    native::ic::PlayerStore store;
    bool enabled = false;
    std::string scanner;
    std::string original;
    bool load(const fs::path &file, std::wstring &error);
    bool save(const fs::path &file, std::wstring &error);
    bool edit(std::string &id, std::string name, const std::string &initials,
              const std::string &avatar, const std::string &color, std::wstring &error);
    bool prepare(native::LaunchSettings &launch, const fs::path &assets,
                 native::ic::Identity &identity, std::wstring &error) const;
};

struct InsiderPanel {
    Insider profiles;
    native::achievements::Library library;
    native::achievements::Catalogue game;
    native::achievements::ProgressSnapshot progress;
    std::vector<native::detail::EmbeddedInsiderAvatar> avatars;
    std::vector<std::pair<std::string,std::string>> titles;
    std::string selected, family;
    int filter = 0, award = -1;
    fs::path cache;
    bool open(const fs::path &file, const fs::path &tables, const std::vector<Table> &games,
              std::size_t selection, std::wstring &error);
    bool earned(const native::json::Value &entry) const;
    std::vector<int> visible() const;
};
} // namespace kiki::lite::ui
