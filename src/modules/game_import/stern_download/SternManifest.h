#pragma once

#include "../../game_library/stern/SternGameCode.h"

#include <string>
#include <string_view>
#include <vector>

// The cached publisher listing supplements the embedded catalog. Account
// grants and runtime support are always evaluated separately.
namespace kiki::native::stern_manifest {

inline constexpr wchar_t kSdCardsUrl[] =
    L"https://www.sternpinball.com/support/sd-cards/";

bool parseSdCardsHtml(std::string_view html,
                      std::vector<stern::SdImage> *images,
                      std::wstring *error);

std::vector<stern::SdImage> publisherImages(const std::vector<stern::SdImage> &releases);
std::vector<stern::SdImage> cachedSdCards(const std::wstring &directory);
bool fetchSdCards(std::vector<stern::SdImage> *images, std::wstring *error,
                  const std::wstring &cacheDirectory = {});

}  // namespace kiki::native::stern_manifest
