#pragma once

#include "SternReleaseCatalog.h"

namespace kiki::native::stern {

struct ParsedName {
    std::wstring title;
    std::wstring edition;
    int year = 0;
};

std::wstring trim(std::wstring value);
std::wstring normalized(std::wstring_view value);
std::wstring foldedForSearch(std::wstring_view value);
ParsedName parseName(std::wstring_view value);
std::size_t titleDistance(const ParsedName &detected,
                          const Release &release);
bool editionMatches(const ParsedName &detected, const Release &release);
bool exactTitle(const ParsedName &detected, const Release &release);

}  // namespace kiki::native::stern
