#pragma once
#include "Strings.h"
#include <string>
#include <string_view>

namespace kiki::lite::ui {
inline bool liteMenus(std::string *data) {
    const auto option = [](const char *key,const char *label) {
        std::string text;
        for (char c : std::string_view(label))
            text += c == '&' ? "&amp;" : c == '<' ? "&lt;" : std::string(1,c);
        return std::string("<option value=\"") + key + "\">" + text + "</option>";
    };
    const auto menu = [&](const char *id, const std::string &options) {
        const auto tag = data->find(std::string("<select id=\"")+id+"\"");
        const auto start = data->find('>',tag);
        const auto end = data->find("</select>",start);
        if (end == std::string::npos) return false;
        data->replace(start+1,end-start-1,options);
        return true;
    };
    return menu("view",option("lights",strings::lights)+option("switches",strings::switches)+
                        option("mechanisms",strings::mechs)) &&
           menu("inventory-filter",option("all",strings::all)+option("light",strings::lights)+
                option("switch",strings::switches)+option("motor",strings::motors)+option("driver",strings::drivers));
}

} // namespace kiki::lite::ui
