#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::stern {

struct Release {
    std::wstring title;
    std::wstring edition;
    int year = 0;
    std::vector<std::wstring> aliases;
    std::wstring manufacturer = L"Stern";
};

struct Match {
    const Release *release = nullptr;
    bool exact = false;
    std::size_t distance = 0;
};

struct ReleaseSearchResult {
    const Release *release = nullptr;
    std::size_t matchStart = 0;
    std::size_t matchLength = 0;
};

const std::vector<Release> &releaseCatalog();
std::wstring displayName(const Release &release);
std::wstring displayNameForExactReleaseMatch(std::wstring_view detectedName);
std::wstring windowsSafeFolderName(std::wstring_view proposedName);
std::wstring folderName(const Release &release);
Match matchRelease(std::wstring_view detectedName);
std::vector<const Release *> suggestReleases(std::wstring_view detectedName,
                                             std::size_t maximum = 8);
std::vector<ReleaseSearchResult> searchReleases(std::wstring_view query);

}  // namespace kiki::native::stern
