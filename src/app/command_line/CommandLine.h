#pragma once

#include "../../platform/windows/PortableEnvironment.h"

#include <cstdint>
#include <string>
#include <vector>

namespace kiki::native::cli {

enum class UpdateScope { All, Frontend };

struct Options {
    bool diagnose = false;
    bool help = false;
    bool autoStart = false;
    bool startMinimized = false;
    bool headless = false;
    bool displayOnly = false;
    bool applyUpdate = false;
    bool deferUpdateRestart = false;
    bool includeVpxPackage = false;
    bool allowStableSignedFeed = false;
    // The edition's own update source: check it, or apply it without prompts.
    bool checkEditionUpdate = false;
    bool applyEditionUpdate = false;
    // The edition's own VPX support: check it, or install or repair it.
    bool checkEditionSupport = false;
    bool installEditionSupport = false;
    std::wstring updateLink;
    std::wstring publisherKeyPath;
    std::wstring replayLogPath;
    UpdateScope updateScope = UpdateScope::All;
    std::vector<std::wstring> extractArguments;
    std::vector<std::wstring> systemPackageArguments;
    std::uint32_t runForMilliseconds = 0;
    LaunchSettings settings;
};

std::vector<std::wstring> arguments();

bool parse(const std::vector<std::wstring> &arguments, Options *options,
           std::wstring *error = nullptr);

}  // namespace kiki::native::cli
