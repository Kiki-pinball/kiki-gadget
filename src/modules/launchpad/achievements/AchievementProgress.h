#pragma once
#include "AchievementLibrary.h"
#include "AchievementsView.h"
#include "../../../platform/windows/PortableEnvironment.h"
#include <algorithm>
#include <cctype>

namespace kiki::native::achievements {
struct ProgressSnapshot {
    std::map<std::string, AwardProgress> awards;
    bool progressLoaded = false;
    bool failed = false;
    std::wstring progressMessage;
    void read(const ViewerContext &context, const Catalogue &catalogue, const std::string &playerUuid,
              const std::wstring *selectedState, const std::wstring *selectedProfile) {
        awards.clear();progressLoaded=false;
        progressMessage=L"Select a player in Insider Connected to see earned achievements.";
        if(playerUuid.size()!=36 || playerUuid.find_first_not_of("0123456789abcdefABCDEF-")!=std::string::npos)return;
        if(!context.historyRoot.empty()) {
            auto uuid=playerUuid;
            std::transform(uuid.begin(),uuid.end(),uuid.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
            const auto family=achievementGameFamily(catalogue.gameId);
            const auto history=std::filesystem::path(context.historyRoot)/family/(uuid+".json");
            std::error_code ec;
            const bool exists=std::filesystem::exists(history,ec);
            if(ec){failed=true;progressMessage=L"Achievement history could not be inspected.";return;}
            if(exists) {
                progressLoaded=loadAwardProgress(history,uuid,&awards,&progressMessage,family);
                failed=!progressLoaded;
                if(progressLoaded)progressMessage=L"Showing this player's earned achievements across editions and versions. Refresh after playing.";
                return;
            }
        }
        std::wstring statePath;
        const auto matches=[&](const std::wstring &profile) {
            const auto id=utf8(profile);
            return achievementGameFamily(id.substr(0,id.find('/')))==catalogue.gameId;
        };
        for(const auto &game:context.games)if(matches(game.profile)){statePath=game.statePath;break;}
        if(statePath.empty() && selectedState && selectedProfile && matches(*selectedProfile))statePath=*selectedState;
        progressMessage=L"No saved progress for this player and game yet. You can browse all achievements and refresh after playing.";
        if(statePath.empty())return;
        const auto save=std::filesystem::path(statePath)/L"local_ic"/L"player_data"/(wide(playerUuid)+L".json");
        std::error_code ec;
        const bool exists=std::filesystem::exists(save,ec);
        if(ec){failed=true;progressMessage=L"Saved progress could not be inspected.";return;}
        if(!exists)return;
        progressLoaded=loadAwardProgress(save,playerUuid,&awards,&progressMessage);
        failed=!progressLoaded && progressMessage!=L"No achievement progress has been recorded yet.";
        if(progressLoaded)progressMessage=L"Showing saved achievements for the selected player. Refresh after a game finishes.";
    }
};
} // namespace kiki::native::achievements
