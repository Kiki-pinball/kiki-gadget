#pragma once

#include "../../game_library/stern/SternGameCode.h"

#include <string>
#include <string_view>
#include <vector>

/* The public page is queried only from the explicit "Check Stern" action.
 * Its entries are intentionally session-only: Kiki's shipped catalog remains
 * the offline default and is never silently replaced by web data. */
namespace kiki::native::stern_manifest {

inline constexpr wchar_t kSdCardsUrl[] =
    L"https://www.sternpinball.com/support/sd-cards/";

bool parseSdCardsHtml(std::string_view html,
                      std::vector<stern::SdImage> *images,
                      std::wstring *error);

bool fetchSdCards(std::vector<stern::SdImage> *images, std::wstring *error);

}  // namespace kiki::native::stern_manifest
