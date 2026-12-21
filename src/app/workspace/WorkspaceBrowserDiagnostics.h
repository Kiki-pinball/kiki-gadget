#pragma once

#include "DiagnosticsHost.h"
#include "modules/workspace/presentation/BrowserDiagnosticsFrame.h"

namespace kiki::native::workspace {

// UI-thread ownership of requested inputs and activity observation. Runtime
// sampling and JSON encoding are separately owned workers.
class BrowserDiagnostics {
public:
    void synchronize(DiagnosticsHost *owner);
    void view(DiagnosticsHost *owner, const std::string &mode, const std::string &game);
    void release(DiagnosticsHost *owner, bool abandon = false);
    void service(DiagnosticsHost *owner, bool visible);
    bool action(DiagnosticsHost *owner, HWND window, const std::string &command);
    bool binding(DiagnosticsHost *owner, const std::wstring &binding);
    browser_diagnostics::Frame snapshot() const;
    const std::string &mode() const { return frame_.view; }
    const std::string &game() const { return frame_.gameId; }
    std::string token() const { return std::to_string(revision_); }
    bool needsService() const { return visible_ || !frame_.held.empty() || !pulses_.empty(); }

private:
    bool send(DiagnosticsHost *owner, const std::wstring &id, const std::string &operation);
    bool matchesSource() const;
    void resetActivity(DiagnosticsHost *owner);
    browser_diagnostics::Frame frame_;
    std::wstring scope_, session_;
    std::uint64_t revision_ = 1, dropBaseline_ = 0;
    bool activityStarted_ = false, visible_ = false, switchesAvailable_ = false;
    std::wstring actionStatus_;
    std::map<std::wstring, std::uint64_t> pulses_;
    std::map<std::wstring, std::wstring> bindings_;
};

}  // namespace kiki::native::workspace
