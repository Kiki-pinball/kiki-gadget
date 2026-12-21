#pragma once
#include <string>

namespace kiki::native::backglass::media_installation {
struct Source { std::wstring download, row; };
std::wstring stableSource(const std::wstring &url, bool asset = false);
struct Installed {
    std::wstring path;
    Source source;
    bool matches(const std::wstring &row) const {
        const auto identity = stableSource(row, true);
        return !path.empty() && !identity.empty() &&
            (source.row.empty() ? stableSource(source.download) : source.row) == identity;
    }
};
enum class Action { Install, Replace, Remove };
inline Action actionFor(const Installed &installed, const std::wstring &row, bool anyInstalled) {
    return installed.matches(row) ? Action::Remove : anyInstalled ? Action::Replace : Action::Install;
}
inline const wchar_t *actionLabel(Action action, bool topper) {
    switch (action) {
        case Action::Remove: return topper ? L"Remove topper" : L"Remove backglass";
        case Action::Replace: return topper ? L"Replace topper" : L"Replace backglass";
        case Action::Install: return L"Download and install";
    }
    return L"Download and install";
}
inline constexpr wchar_t installedLabel[] = L"Installed";
inline std::wstring driveRow(const std::wstring &id) { return id.empty() ? std::wstring() : L"drive:" + id; }
} // namespace kiki::native::backglass::media_installation
