#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::release_descriptions {

enum class Component { Gadget, Plugin, Runtime };

struct Description {
    std::wstring version;
    std::vector<std::wstring> plain;
    std::vector<std::wstring> technical;
};

bool parse(std::string_view json, Component component,
           Description *description, std::wstring *error = nullptr);
bool loadEmbedded(Component component, Description *description,
                  std::wstring *error = nullptr);
std::wstring formatForPrompt(const Description &description,
                             std::wstring_view offeredVersion);

}  // namespace kiki::native::release_descriptions
