#pragma once

#include "modules/launchpad/vps_feedback/VpsFeedback.h"
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::table_permissions {

using vps_feedback::Release;

enum class Credit { Manual, BaseTable, Table };

struct Contributor {
    std::wstring name;
    Credit credit = Credit::Manual;
    bool approved = false;
    std::wstring note;
};

struct Checklist {
    std::vector<Contributor> people;
    std::wstring plan;

    size_t approved() const;
    bool contains(std::wstring_view name) const;
    bool add(std::wstring_view name);
    bool remove(size_t index);
    void includeCredits(const Release &release);
    void changePlan(const std::wstring &description);
};

std::wstring displayName(std::wstring_view name);
bool sameName(std::wstring_view a, std::wstring_view b);
std::wstring draft(const Release &release, const std::wstring &author, const std::wstring &plan);

// Mirrors of one VPS file and version share a checklist. A different version
// or table gets a new record, even when the display title is identical.
class Store {
public:
    bool load(const std::filesystem::path &config, const Release &release, Checklist &list);
    // Refuse a stale write if another instance has saved since load().
    bool save(const Checklist &list);
private:
    std::filesystem::path file_;
    std::string key_, snapshot_;
};

} // namespace kiki::native::table_permissions
