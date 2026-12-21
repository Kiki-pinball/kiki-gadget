#pragma once

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace kiki::native::companion_files {
enum class LayoutFormat { ScoreView, Nixie };

inline bool pluginHasId(const std::filesystem::path &path, std::string_view id) {
    std::ifstream input(path, std::ios::binary);
    std::string line;
    bool configuration = false;
    while (std::getline(input, line)) {
        line.erase(std::remove_if(line.begin(), line.end(), [](unsigned char c) { return std::isspace(c); }), line.end());
        if (line.starts_with("[")) configuration = line == "[configuration]";
        if (configuration && line == "id=\"" + std::string(id) + "\"") return true;
    }
    return false;
}

// Inspect the selected installation, never the table directory or global INI location.
// The renderer was renamed within VPX 10.8.1; the application version alone is ambiguous.
inline LayoutFormat layoutFormatForPlugins(const std::filesystem::path &plugins) {
    const auto plugin = plugins / "nixie";
#ifdef _WIN32
    const auto library = "plugin-nixie64.dll";
#elif defined(__APPLE__)
    const auto library = "plugin-nixie.dylib";
#else
    const auto library = "plugin-nixie.so";
#endif
    std::error_code error;
    return std::filesystem::is_regular_file(plugin / library, error) &&
        pluginHasId(plugin / "plugin.cfg", "Nixie") ? LayoutFormat::Nixie : LayoutFormat::ScoreView;
}

inline LayoutFormat layoutFormat(const std::filesystem::path &executable) {
    if (executable.empty()) return LayoutFormat::ScoreView;
    return layoutFormatForPlugins(executable.parent_path() / "plugins");
}

inline const char *rendererSection(LayoutFormat format) {
    return format == LayoutFormat::Nixie ? "Plugin.Nixie" : "Plugin.ScoreView";
}

// SCV is indentation-sensitive. Keep its indentation unit, values, comments and
// relative asset references while nesting the complete old layout in ScoreView.
// The caller preserves the source and uses create-new for the converted companion.
inline bool convertScvToNix(std::string_view input, std::string *output, std::wstring *error) {
    const auto fail = [&](const wchar_t *message) { if (error) *error = message; return false; };
    if (!output) return fail(L"No layout destination was supplied.");
    output->clear();
    if (input.starts_with("\xEF\xBB\xBF")) input.remove_prefix(3);
    std::string indent;
    bool visuals = false, field = false;
    for (std::size_t pos = 0; pos < input.size();) {
        const auto end = input.find('\n', pos);
        auto line = input.substr(pos, end == std::string_view::npos ? input.size()-pos : end-pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const auto start = line.find_first_not_of(" \t");
        if (start != std::string_view::npos && line[start] != '#') {
            if (line.find(':', start) == std::string_view::npos)
                return fail(L"The ScoreView layout has an unsupported field. Keep it and correct the layout before converting.");
            if (start == 0) {
                if (!(line.starts_with("Width:") || line.starts_with("Height:") ||
                      line.starts_with("Fit:") || line.starts_with("Visuals:")))
                    return fail(L"The layout is not a legacy ScoreView layout; it was not converted.");
                visuals |= line.starts_with("Visuals:");
            } else if (indent.empty()) indent = std::string(line.substr(0,start));
            field = true;
        }
        if (end == std::string_view::npos) break;
        pos = end + 1;
    }
    if (!field || !visuals || indent.empty())
        return fail(L"The ScoreView layout has no visual content to convert.");
    const std::string newline = input.find("\r\n") != std::string_view::npos ? "\r\n" : "\n";
    *output = "- ScoreView" + newline;
    for (std::size_t pos=0; pos<input.size();) {
        const auto end=input.find('\n',pos);
        const auto length=end==std::string_view::npos ? input.size()-pos : end-pos+1;
        output->append(indent).append(input.substr(pos,length));
        pos+=length;
    }
    if (error) error->clear();
    return true;
}
} // namespace kiki::native::companion_files
