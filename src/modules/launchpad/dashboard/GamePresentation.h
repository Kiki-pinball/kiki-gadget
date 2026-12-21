#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::launchpad::dashboard {

std::wstring selectedPathName(std::wstring_view path);

struct ItemPreference {
    std::wstring directory;
    std::wstring displayName;
    std::wstring artworkPath;
    bool favorite = false;
    bool updateNotifications = true;
};

struct DiscoveredItem {
    std::wstring directory;
    std::wstring detectedName;
};

struct PresentedItem {
    std::size_t discoveredIndex = 0;
    std::wstring displayName;
    std::wstring artworkPath;
    bool favorite = false;
};

const ItemPreference *findPreference(
    const std::vector<ItemPreference> &preferences,
    std::wstring_view directory);
void setDisplayName(std::vector<ItemPreference> *preferences,
                    std::wstring_view directory,
                    std::wstring_view displayName);
void setUpdateNotifications(std::vector<ItemPreference> *preferences,
                            std::wstring_view directory, bool enabled);
void setFavorite(std::vector<ItemPreference> *preferences,
                 std::wstring_view directory, bool favorite);
void setArtworkPath(std::vector<ItemPreference> *preferences,
                    std::wstring_view directory,
                    std::wstring_view artworkPath);
void removePreference(std::vector<ItemPreference> *preferences,
                      std::wstring_view directory);
std::vector<PresentedItem> presentFavoritesFirstAndAlphabetically(
    const std::vector<DiscoveredItem> &items,
    const std::vector<ItemPreference> &preferences);

}  // namespace kiki::launchpad::dashboard
