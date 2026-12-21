#include "KikiGadgetOperations.h"

namespace kiki::gadget_app {

void writeConsole(const std::wstring &text, bool error) {
    HANDLE output = GetStdHandle(error ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    // Preserve redirected output for CLI callers without creating a console
    // when the GUI is launched from Explorer.
    if (!output || output == INVALID_HANDLE_VALUE) {
        if (!AttachConsole(ATTACH_PARENT_PROCESS) &&
            GetLastError() != ERROR_ACCESS_DENIED)
            return;
        output = GetStdHandle(error ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
        if (!output || output == INVALID_HANDLE_VALUE) return;
    }
    DWORD written = 0;
    DWORD mode = 0;
    if (GetConsoleMode(output, &mode)) {
        WriteConsoleW(output, text.data(), static_cast<DWORD>(text.size()),
                      &written, nullptr);
    } else {
        const std::string encoded = kiki::native::utf8(text);
        WriteFile(output, encoded.data(), static_cast<DWORD>(encoded.size()),
                  &written, nullptr);
    }
}

std::wstring diagnosticText(const AppState &state) {
    std::wstring output = L"kiki native diagnostics\r\nVersion: " + versionText();
    output += L"\r\nExecutable: " + state.paths.executable;
    output += L"\r\nPortable data: " + state.paths.dataRoot;
    output += L"\r\nConfiguration: " + state.paths.configFile;
    output += L"\r\nSession log: " + state.paths.sessionLog;
    output += L"\r\nRuntime: " + state.probe.detail;
    if (!state.probe.path.empty()) output += L" (" + state.probe.path + L")";
    output += L"\r\n";
    return output;
}

}  // namespace kiki::gadget_app
