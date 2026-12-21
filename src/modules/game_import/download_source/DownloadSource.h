#pragma once

#include <string_view>

/* The saved service-manual source. ROM downloads have a separate, temporary
 * Google Drive checkbox in their window and never read or save this choice. */
namespace kiki::native::download_source {

enum class Source { Ask, Manufacturer, KikiDrive };

// The stored spelling: "" (ask), "manufacturer" or "drive" (legacy "stern" is accepted). Anything else reads as
// Ask so a hand-edited setting can never select a source that does not exist.
Source parse(std::wstring_view stored);
std::wstring_view storedValue(Source source);

// The wording every dialog uses for a source, so the choice reads the same
// on the card, in the consent prompt and in Setup.
std::wstring_view title(Source source);
std::wstring_view detail(Source source);

// The host a download is announced against.
inline constexpr std::wstring_view kDriveHost =
    L"drive.usercontent.google.com";

}  // namespace kiki::native::download_source
