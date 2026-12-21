#include "KikiGadgetOperations.h"
#include "app/GadgetVersionText.h"
#include "platform/windows/dialogs/TextEntryDialog.h"
#include "platform/windows/PortableEnvironment.h"
#include <shellapi.h>

namespace kiki::gadget_app {
namespace {
std::wstring issueUrl(const std::wstring &body) {
    std::wstring url = L"https://github.com/Kiki-pinball/kiki/issues/new?body=";
    constexpr wchar_t hex[] = L"0123456789ABCDEF";
    for (unsigned char c : native::utf8(body)) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            url += static_cast<wchar_t>(c);
        } else {
            url += L'%';
            url += hex[c >> 4];
            url += hex[c & 15];
        }
    }
    return url;
}
}

void showSelectedGameBugs(AppState *state) {
    if (!state || !selectedSimpleTable(state)) return;
    // Only include known public values. Table names, paths and logs can identify users.
    std::wstring draft = L"Steps to reproduce:\r\n\r\nExpected:\r\n\r\nActual:\r\n\r\n"
        L"Gadget " + native::wide(KIKI_GADGET_VERSION) + L" on Windows"
        L"\r\nVPX session running: " + (state->remoteSession.running() ? L"yes" : L"no");
    native::text_entry::Options options;
    options.acceptLabel = L"Open GitHub";
    options.multiline = true;
    options.textLimit = 1900;
    options.detail = L"Remove personal details and private game information. Open GitHub shares this text with GitHub in your browser. You submit the issue there.";
    options.problemWith = [](const std::wstring &text) -> std::wstring {
        if (text.empty()) return L"Enter a description.";
        if (issueUrl(text).size() > 2000) return L"Shorten the draft to fit the browser link.";
        return {};
    };
    while (native::text_entry::show(state->window, L"Bugs", L"Review your issue draft",
                                    draft, &draft, dialogTheme(state), options)) {
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(state->window, L"open", issueUrl(draft).c_str(),
                                                   nullptr, nullptr, SW_SHOWNORMAL)) > 32) return;
        native::notice::show(state->window, L"Windows could not open GitHub. Copy the draft or try again.",
                             L"Bugs", MB_OK | MB_ICONWARNING);
    }
}
} // namespace kiki::gadget_app
