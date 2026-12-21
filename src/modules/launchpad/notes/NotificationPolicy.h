#pragma once

#include <algorithm>
#include <string>
#include <vector>

namespace kiki::native::notifications {
inline constexpr unsigned lifetimeMilliseconds = 6000;
inline constexpr wchar_t hideLabel[] = L"Don't show this again";
enum class Category { LaunchNote };
struct Preferences {
    bool launchNotes = true;
    std::vector<std::wstring> hidden;
    bool isHidden(const std::wstring &key) const {
        return std::find(hidden.begin(), hidden.end(), key) != hidden.end();
    }
    bool allows(Category category, const std::wstring &key) const {
        return category == Category::LaunchNote && launchNotes && !isHidden(key);
    }
    void hide(const std::wstring &key, bool value = true) {
        hidden.erase(std::remove(hidden.begin(), hidden.end(), key), hidden.end());
        if (value && !key.empty()) hidden.push_back(key);
    }
};
} // namespace kiki::native::notifications
