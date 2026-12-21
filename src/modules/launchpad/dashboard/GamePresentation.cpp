#include "GamePresentation.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>

namespace fs = std::filesystem;

namespace kiki::launchpad::dashboard {
namespace {

std::wstring trimmed(std::wstring_view value) {
    std::size_t first = 0;
    while (first < value.size() && std::iswspace(value[first])) ++first;
    std::size_t last = value.size();
    while (last > first && std::iswspace(value[last - 1])) --last;
    return std::wstring(value.substr(first, last - first));
}

std::wstring comparable(std::wstring_view value) {
    std::wstring result(value);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](wchar_t character) { return std::towlower(character); });
    return result;
}

std::wstring comparableDirectory(std::wstring_view value) {
    std::wstring result = comparable(fs::path(value).lexically_normal().wstring());
    std::replace(result.begin(), result.end(), L'/', L'\\');
    while (result.size() > 1 && result.back() == L'\\') result.pop_back();
    while (result.size() >= 2 &&
           result.compare(result.size() - 2, 2, L"\\.") == 0) {
        result.resize(result.size() - 2);
        while (result.size() > 1 && result.back() == L'\\') result.pop_back();
    }
    return result;
}

ItemPreference *mutablePreference(std::vector<ItemPreference> *preferences,
                                  std::wstring_view directory) {
    if (!preferences || directory.empty()) return nullptr;
    const std::wstring key = comparableDirectory(directory);
    const auto found = std::find_if(
        preferences->begin(), preferences->end(), [&](const auto &preference) {
            return comparableDirectory(preference.directory) == key;
        });
    if (found != preferences->end()) return &*found;
    preferences->push_back({std::wstring(directory), {}, {}, false});
    return &preferences->back();
}

void removeEmptyPreference(std::vector<ItemPreference> *preferences,
                           std::wstring_view directory) {
    if (!preferences) return;
    const std::wstring key = comparableDirectory(directory);
    preferences->erase(
        std::remove_if(preferences->begin(), preferences->end(),
                       [&](const auto &preference) {
                           return comparableDirectory(preference.directory) == key &&
                                  preference.displayName.empty() &&
                                  preference.artworkPath.empty() &&
                                  !preference.favorite && preference.updateNotifications;
                       }),
        preferences->end());
}

}  // namespace

std::wstring selectedPathName(std::wstring_view path) {
    const auto end = path.find_last_not_of(L"/\\");
    if (end == std::wstring_view::npos) return {};
    path = path.substr(0, end + 1);
    const auto separator = path.find_last_of(L"/\\");
    return std::wstring(path.substr(
        separator == std::wstring_view::npos ? 0 : separator + 1));
}

const ItemPreference *findPreference(
    const std::vector<ItemPreference> &preferences,
    std::wstring_view directory) {
    const std::wstring key = comparableDirectory(directory);
    const auto found = std::find_if(
        preferences.begin(), preferences.end(), [&](const auto &preference) {
            return comparableDirectory(preference.directory) == key;
        });
    return found == preferences.end() ? nullptr : &*found;
}

void setDisplayName(std::vector<ItemPreference> *preferences,
                    std::wstring_view directory,
                    std::wstring_view displayName) {
    if (auto *preference = mutablePreference(preferences, directory))
        preference->displayName = trimmed(displayName);
    removeEmptyPreference(preferences, directory);
}

void setUpdateNotifications(std::vector<ItemPreference> *preferences,
                            std::wstring_view directory, bool enabled) {
    if (auto *preference = mutablePreference(preferences, directory))
        preference->updateNotifications = enabled;
    removeEmptyPreference(preferences, directory);
}

void setFavorite(std::vector<ItemPreference> *preferences,
                 std::wstring_view directory, bool favorite) {
    if (auto *preference = mutablePreference(preferences, directory))
        preference->favorite = favorite;
    removeEmptyPreference(preferences, directory);
}

void setArtworkPath(std::vector<ItemPreference> *preferences,
                    std::wstring_view directory,
                    std::wstring_view artworkPath) {
    if (auto *preference = mutablePreference(preferences, directory))
        preference->artworkPath = trimmed(artworkPath);
    removeEmptyPreference(preferences, directory);
}

void removePreference(std::vector<ItemPreference> *preferences,
                      std::wstring_view directory) {
    if (!preferences) return;
    const std::wstring key = comparableDirectory(directory);
    preferences->erase(
        std::remove_if(preferences->begin(), preferences->end(),
                       [&](const auto &preference) {
                           return comparableDirectory(preference.directory) == key;
                       }),
        preferences->end());
}

std::vector<PresentedItem> presentFavoritesFirstAndAlphabetically(
    const std::vector<DiscoveredItem> &items,
    const std::vector<ItemPreference> &preferences) {
    std::vector<PresentedItem> result;
    result.reserve(items.size());
    for (std::size_t index = 0; index < items.size(); ++index) {
        const ItemPreference *preference =
            findPreference(preferences, items[index].directory);
        PresentedItem item;
        item.discoveredIndex = index;
        item.displayName = preference && !preference->displayName.empty()
            ? preference->displayName : items[index].detectedName;
        if (preference) {
            item.artworkPath = preference->artworkPath;
            item.favorite = preference->favorite;
        }
        result.push_back(std::move(item));
    }
    std::stable_sort(result.begin(), result.end(), [&](const auto &left,
                                                        const auto &right) {
        if (left.favorite != right.favorite) return left.favorite;
        const std::wstring leftName = comparable(left.displayName);
        const std::wstring rightName = comparable(right.displayName);
        if (leftName != rightName) return leftName < rightName;
        return comparableDirectory(items[left.discoveredIndex].directory) <
               comparableDirectory(items[right.discoveredIndex].directory);
    });
    return result;
}

}  // namespace kiki::launchpad::dashboard
