#pragma once

#include <string>

namespace kiki::launchpad::dashboard::extracted_game_artwork {

// Returns a conservative playfield image when one is present, otherwise the
// game's own LCD logo. Empty means the extracted root offers no useful image.
std::wstring discover(const std::wstring &extractedRoot);

}  // namespace kiki::launchpad::dashboard::extracted_game_artwork
