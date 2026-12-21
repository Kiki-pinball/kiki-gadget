#pragma once

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::visual_pinball_update {
// Match VPINBALL_SHA in kiki-vpx-plugin/platforms/config.sh. All desktop hosts
// use the same tag, SDK build and version rules.
inline constexpr wchar_t kHostCommit[] = L"01908a0fbcfed59c40bb37f69bade2c36c857fe0";
inline const std::wstring kRelease = L"10.9.0";
inline const std::wstring kRevision = L"7328";

inline std::wstring buildName() {
    return kRelease + L"-" + kRevision + L"-" + std::wstring(kHostCommit, 9);
}
inline std::wstring hostUrl(const std::wstring &name) {
    return L"https://github.com/vpinball/vpinball/releases/download/v" + buildName() + L"/" + name;
}

inline bool isSupportedVersion(const std::vector<std::uint64_t> &version) {
    return version.size() == 4 && version[0] == 10 && version[1] == 9;
}

inline std::vector<std::uint64_t> buildBannerVersion(
    std::string_view text, std::string_view platform = "windows") {
    // VP_VERSION_STRING_FULL_LITERAL, also printed by VPX's -v command.
    // Standalone Windows builds omit VERSIONINFO; never infer from a filename.
    if (text.empty() || text.front() != 'v') return {};
    text.remove_prefix(1);
    std::vector<std::uint64_t> version;
    auto number = [&]() {
        std::uint64_t value = 0;
        const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        if (result.ec != std::errc{} || result.ptr == text.data() || value > 65535) return false;
        text.remove_prefix(static_cast<std::size_t>(result.ptr - text.data()));
        version.push_back(value);
        return true;
    };
    auto take = [&](std::string_view prefix) {
        if (text.substr(0, prefix.size()) != prefix) return false;
        text.remove_prefix(prefix.size());
        return true;
    };
    if (!number() || !take(".") || !number() || !take(".") || !number()) return {};
    if (text.substr(0, 6) == " Alpha") take(" Alpha");
    else if (text.substr(0, 5) == " Beta") take(" Beta");
    else if (text.substr(0, 3) == " RC") take(" RC");
    if (!take(" (Rev. ") || !number() || !take(" (")) return {};
    const auto endHash = text.find(')');
    if (endHash < 7 || endHash > 40) return {};
    for (const char character : text.substr(0, endHash))
        if (!((character >= '0' && character <= '9') ||
              (character >= 'a' && character <= 'f'))) return {};
    text.remove_prefix(endHash);
    if (!take("), ") || !take(platform)) return {};
    return text == " BGFX 64bits)" ? version : std::vector<std::uint64_t>{};
}
} // namespace kiki::native::visual_pinball_update
