#pragma once

#include <TargetPlatforms.h>
#include <string>
#include <string_view>

namespace kiki::native::card {

// Windows can inspect a prepared game for a separately installed engine.
// Recognizing its ELF files grants neither a card reader nor runtime admission.
// The build's TargetPlatforms.h supplies `additional` and `hasReader`.
inline constexpr bool hasFormat = !additional.platform.empty();
inline constexpr bool extended(std::string_view platform) {
    return hasFormat && platform == additional.platform;
}
inline constexpr bool extendedAbi(std::string_view abi) {
    return hasFormat && abi == additional.abi;
}
inline constexpr bool extendedElf(unsigned elfClass, unsigned machine) {
    return hasFormat && elfClass == additional.elfClass && machine == additional.elfMachine;
}
inline constexpr bool supports(std::string_view platform) {
    return platform == "spike2" || extended(platform);
}

inline bool readable(bool encrypted, std::wstring *error) {
    if (hasReader || !encrypted) return true;
    if (error) *error = L"This build cannot import encrypted SD cards. Select an open SPIKE 2 image.";
    return false;
}

}  // namespace kiki::native::card
