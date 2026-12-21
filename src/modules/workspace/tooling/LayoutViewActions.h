#pragma once
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::layout_editor {
inline std::vector<std::string> viewActionParts(const std::string &action) {
    std::vector<std::string> parts;
    size_t begin = 0;
    do {
        const auto end = action.find(':', begin);
        parts.push_back(action.substr(begin, end == std::string::npos ? end : end - begin));
        if (end == std::string::npos) break;
        begin = end + 1;
    } while (true);
    return parts;
}
inline bool viewIdentifier(std::string_view value, bool empty = false) {
    if ((!empty && value.empty()) || value.size() > 96) return false;
    for (const unsigned char c : value)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.')) return false;
    return true;
}
inline bool diagnosticsView(std::string_view view) {
    return view == "editor" || view == "lights" || view == "switches" ||
        view == "devices" || view == "matrix" || view == "mechanisms" || view == "replay";
}
inline bool playfieldView(std::string_view view) {
    return view == "editor" || view == "lights" || view == "switches" || view == "mechanisms" || view == "replay";
}
inline bool validDiagnosticsAction(const std::string &action) {
    const auto parts = viewActionParts(action);
    if (parts.size() == 3 && parts[0] == "window")
        return playfieldView(parts[1]) && viewIdentifier(parts[2], true);
    if (parts.size() == 3 && parts[0] == "view")
        return diagnosticsView(parts[1]) && viewIdentifier(parts[2], true);
    if (parts.size() < 3 || (parts[0] != "switch" && parts[0] != "inventory")) return false;
    std::uint64_t token = 0;
    const auto parsed = std::from_chars(parts[1].data(), parts[1].data() + parts[1].size(), token);
    if (!token || parsed.ec != std::errc{} || parsed.ptr != parts[1].data() + parts[1].size()) return false;
    if (parts[0] == "inventory") return parts.size() == 3 && parts[2] == "reset";
    if (parts.size() == 3) return parts[2] == "release-all" || parts[2] == "history";
    if (parts.size() != 4) return false;
    if (parts[2] == "ownership") return parts[3] == "0" || parts[3] == "1";
    if (parts[2] == "quick")
        return parts[3] == "start" || parts[3] == "coin" || parts[3] == "select" ||
            parts[3] == "back" || parts[3] == "minus" || parts[3] == "plus" ||
            parts[3] == "left" || parts[3] == "right" || parts[3] == "action";
    return (parts[2] == "tap" || parts[2] == "hold" || parts[2] == "release" ||
            parts[2] == "bind" || parts[2] == "unbind") && viewIdentifier(parts[3]);
}
inline bool validViewAction(const std::string &action) {
    if (action.size() > 240) return false;
    if (validDiagnosticsAction(action)) return true;
    constexpr std::string_view fixed = "|open|play|step|back|restart|final|difference|runtime-a|runtime-b|analyze|baseline|fade|previous-page|next-page|details|";
    if (action.empty() || action.find('|') != std::string::npos) return false;
    if (fixed.find("|" + action + "|") != std::string_view::npos) return true;
    const auto split = action.find(':');
    if (split == std::string::npos) return false;
    unsigned value = 0;
    const auto *first = action.data() + split + 1;
    const auto *end = action.data() + action.size();
    const auto parsed = std::from_chars(first, end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end) return false;
    const auto name = action.substr(0, split);
    return (name == "seek" && value <= 10000) ||
        (name == "record") ||
        ((name == "display" || name == "filter" || name == "report") && value <= 2) ||
        (name == "speed" && value <= 3) || (name == "noop" && value <= 1);
}
}
