#pragma once

#include "LayoutFormat.h"
#include "modules/updates/installation/IniFileDetail.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>

namespace kiki::native::companion_files {
inline std::string iniSection(std::string_view input, std::string_view wanted) {
    std::size_t begin=std::string_view::npos;
    for(std::size_t pos=0;pos<input.size();) {
        const auto end=input.find('\n',pos);
        const auto line=input.substr(pos,end==std::string_view::npos ? input.size()-pos : end-pos);
        const auto first=line.find_first_not_of(" \t\r");
        if(first!=std::string_view::npos && line[first]=='[') {
            if(begin!=std::string_view::npos)return std::string(input.substr(begin,pos-begin));
            const auto close=line.find(']',first);
            if(close!=std::string_view::npos) {
                std::string name(line.substr(first+1,close-first-1));
                std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
                if(name==wanted)begin=pos;
            }
        }
        if(end==std::string_view::npos)break;
        pos=end+1;
    }
    return begin==std::string_view::npos ? std::string() : std::string(input.substr(begin));
}

// Only called for a detected Nixie installation. Retire the legacy plugin so an
// in-place VPX update cannot load both renderers; keep the ScoreView output.
// Explicit Nixie values win, but a partial/default section must not lose settings.
inline std::string addNixieSettings(std::string_view input) {
    namespace ini = maintenance::detail;
    std::string result(input);
    const auto newline = ini::newlineOf(result);
    const auto put = [&](const std::string &section, const std::string &key, const std::string &value) {
        const auto found = ini::locate(result, section, key);
        auto setting = key + " = " + value + newline;
        if (found.keyStart == std::string::npos && found.sectionFound && found.sectionEnd && result[found.sectionEnd-1] != '\n')
            setting = newline + setting;
        ini::spliceSetting(&result, found, section, setting, newline);
    };
    const auto carry = [&](const std::string &section, const std::string &key,
                           const std::string &destinationSection, const std::string &destinationKey) {
        const auto source = ini::locate(input, section, key);
        if (source.keyStart != std::string::npos && ini::locate(result, destinationSection, destinationKey).keyStart == std::string::npos)
            put(destinationSection, destinationKey, source.rawValue);
    };
    carry("Plugin.ScoreView", "Enable", "Plugin.Nixie", "Enable");
    carry("Plugin.ScoreView", "LayoutFolder", "Plugin.Nixie", "LayoutFolder");
    for (const auto *section : {"ScoreView", "Backglass", "Topper"})
        carry(section, "Priority.ScoreView", section, "Priority.Nixie");
    if (ini::locate(input, "Plugin.ScoreView", "Enable").keyStart != std::string::npos) {
        const auto legacy = ini::locate(result, "Plugin.ScoreView", "Enable");
        const auto value = ini::trim(std::string_view(legacy.rawValue).substr(0, legacy.rawValue.find_first_of(";#")));
        if (value != "0" || legacy.keyLines.size() != 1)
            put("Plugin.ScoreView", "Enable", "0");
    }
    return result;
}
inline bool needsNixieSettings(const std::filesystem::path &path) {
    if(path.empty())return false;
    std::ifstream input(path,std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(input)),{});
    return addNixieSettings(bytes)!=bytes;
}
} // namespace kiki::native::companion_files
