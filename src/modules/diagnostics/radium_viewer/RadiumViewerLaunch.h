#pragma once

#include <string>
#include <cstdint>
#include <vector>

namespace kiki::native::radium_viewer {
inline constexpr wchar_t packagedExecutable[] = L"Kiki-Radium-Editor.exe";
#ifndef KIKI_VIEWER_ID
#define KIKI_VIEWER_ID L""
#endif
inline constexpr wchar_t installerFileId[] = KIKI_VIEWER_ID;
inline constexpr std::uint64_t installerBytes = 69068076;
inline constexpr char installerSha256[] = "ca3b8f4105e50b2a4c396a646d142e73390e8936b29746b1fdec53b840597fff";

struct LaunchPlan {
    std::wstring executable;
    // Includes argv[0], as required by application_launch::launch.
    std::vector<std::wstring> arguments;
};

std::wstring defaultDirectory();
bool validateDirectory(const std::wstring &directory, std::wstring *error);
bool prepareLaunch(const std::wstring &directory, const std::wstring &gameRoot,
                   LaunchPlan *plan, std::wstring *error);

}  // namespace kiki::native::radium_viewer
