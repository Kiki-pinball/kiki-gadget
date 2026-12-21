#pragma once

#include <atomic>
#include <string>
#include <string_view>

namespace kiki::native::table_permissions {

enum class Forum { Universe, Forums, Nirvana };

struct Recipient {
    Forum forum = Forum::Universe;
    std::wstring memberId, profile;
    const wchar_t *site() const;
    bool addressed() const { return !memberId.empty(); }
    std::wstring composer() const;
};

Recipient defaultRecipient(std::wstring_view releaseUrl);
Recipient fromProfile(std::wstring_view link);
std::wstring memberName(const std::wstring &author);
std::wstring memberSearch(const std::wstring &author);
Recipient exactMember(std::string_view html, const std::wstring &author);
bool findMember(const std::wstring &author, const std::atomic<bool> &cancelled, Recipient &candidate);

} // namespace kiki::native::table_permissions
