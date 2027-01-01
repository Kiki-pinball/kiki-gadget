#pragma once

#include "core/SignedUpdateContract.h"
#include <filesystem>
#include <map>
#include <string_view>

namespace kiki::native::runtime_updates {
inline constexpr unsigned intervalSeconds=30*60;
inline constexpr wchar_t publicFeed[]=L"https://github.com/Kiki-pinball/kiki/releases/latest/download/kiki-stable-feed.json";
inline constexpr wchar_t developerFeedPrefix[] =
    L"https://github.com/Kiki-pinball/kiki/releases/download/developer-files/kiki-stable-feed-v";
// Older installations saved the repository as "Kiki". Only the two exact
// defaults may opt into the release pipeline. Preserve custom and pinned URLs.
inline bool isPublicFeed(std::wstring_view url) {
    return url == publicFeed ||
           url == L"https://github.com/Kiki-pinball/Kiki/releases/latest/download/kiki-stable-feed.json";
}
enum class Status { NotInstalled, Unavailable, Current, Update, NeedsApp, LocalPreview };
using Receipt=std::map<std::string,std::string>;

bool hasPrivateFeed();
std::wstring feedFor(const std::wstring &configured, bool publicRelease);
// First-time setup can run before the first app update check.
std::wstring setupFeed(const std::wstring &configured);
// Recognize a previous Public release still paired with a newly updated
// application. Local installations do not require a release receipt.
bool needsMatchingRuntime(const std::filesystem::path &root);
Status compare(const std::filesystem::path &root, const update::Contract &contract, bool manual,
               const std::wstring &appVersion, Receipt &installed);
} // namespace kiki::native::runtime_updates
