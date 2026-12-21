#pragma once

#include "LayoutFormat.h"
#include <string_view>

namespace kiki::native::companion_files {
// Portable defaults shared by first-time setup and missing display-file repair.
inline constexpr std::string_view starterIni =
    "[Plugin.Kiki]\r\nEnable = 1\r\nDebug = 0\r\n"
    "ImagesPath = kiki\\images\r\nStatesPath = kiki\\states\r\n"
    "\r\n[Plugin.ScoreView]\r\nEnable = 1\r\n"
    "\r\n[ScoreView]\r\nScoreViewOutput = 2\r\n";
inline std::string starterIniFor(LayoutFormat format) {
    std::string result(starterIni);
    if (format == LayoutFormat::Nixie)
        result.replace(result.find("Plugin.ScoreView"), 16, "Plugin.Nixie");
    return result;
}
}  // namespace kiki::native::companion_files
