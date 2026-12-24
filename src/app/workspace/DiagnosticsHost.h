#pragma once

#include "modules/diagnostics/switch_history/SwitchHistoryWindow.h"
#include "modules/workspace/tooling/FirmwareArtworkProvider.h"

namespace kiki::native::workspace {

// Shared state used by the WebView tools, independent of the desktop shell.
struct DiagnosticsHost {
    LaunchSettings playfieldSettings;
    std::string playfieldModel;
    std::shared_ptr<const playfield_bundles::GamePaths> playfieldGames;
    std::unique_ptr<advanced_session::Session> advancedSession;
    std::wstring scope = L"global";
    std::wstring tableDirectory;
    switch_history::Window switchHistory;
};

inline bool hiddenBoardJumper(const std::wstring &manualId) {
    return _wcsicmp(manualId.c_str(), L"C21") == 0 ||
           _wcsicmp(manualId.c_str(), L"C22") == 0 ||
           _wcsicmp(manualId.c_str(), L"C23") == 0;
}
} // namespace kiki::native::workspace
