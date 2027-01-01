#pragma once

#include <string>
#include <string_view>

namespace kiki::native::release_notes {

// The installed executable determines the version. Receipts come from older
// updaters and may be absent, in which case both editions still have notes.
struct Content {
    std::wstring text;
    bool matchingReceipt = false;
};

inline Content select(std::wstring_view version, std::wstring common, std::wstring edition,
                      std::wstring_view receipt, std::wstring_view fallback) {
    const auto split = receipt.find(L'\n');
    auto label = receipt.substr(0, split);
    if (!label.empty() && label.back() == L'\r') label.remove_suffix(1);
    const bool matching = !receipt.empty() && (split == receipt.npos || label == version);
    if (common.empty() && matching)
        common = receipt.substr(split == receipt.npos ? 0 : split + 1);
    if (common.empty() && edition.empty()) common = fallback;
    if (!edition.empty() && !common.empty()) edition += L"\n\n";
    return {edition + common, matching};
}

inline std::wstring markerName(const std::wstring &application, const std::wstring &version) {
    return L"release-notes-" + application + L"-" + version + L".seen";
}

inline bool initialInstall(bool hasSettings, bool hasPlayer, bool hasReceipt) {
    return !hasSettings && !hasPlayer && !hasReceipt;
}

inline bool shouldShow(bool requested, bool acknowledged, bool ready, bool startingGame) {
    return requested || (!acknowledged && ready && !startingGame);
}

// Put the source in a text node, never a script or a URL. The document
// remains readable as plain text if scripting is unavailable.
inline std::string document(std::string page, std::string_view markdown, const std::string &palette) {
    const std::string colors = "/*KIKI_THEME*/", body = "<!--KIKI_NOTES-->";
    auto at = page.find(colors);
    if (at == page.npos) return {};
    page.replace(at, colors.size(), palette);
    at = page.find(body);
    if (at == page.npos) return {};
    std::string safe;
    safe.reserve(markdown.size());
    for (char c : markdown) {
        if (c == '&') safe += "&amp;";
        else if (c == '<') safe += "&lt;";
        else if (c == '>') safe += "&gt;";
        else safe += c;
    }
    page.replace(at, body.size(), safe);
    return page;
}

} // namespace kiki::native::release_notes
