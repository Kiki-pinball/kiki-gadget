#pragma once

#include <TargetPlatforms.h>
#include <string_view>

namespace kiki::native::linked {

// The same selection applies to inventory, exact launches and discovery.
// Optional system modules use their own independent registry. The build's
// TargetPlatforms.h supplies `platforms`.
inline constexpr const Platform *find(uint32_t id) {
    for (const auto &item : platforms)
        if (item.id == id) return &item;
    return nullptr;
}

inline constexpr const Platform *find(std::string_view name) {
    for (const auto &item : platforms)
        if (item.name == name) return &item;
    return nullptr;
}

inline constexpr bool supports(uint32_t id) { return find(id) != nullptr; }
inline constexpr bool supports(std::string_view name) { return find(name) != nullptr; }

inline constexpr bool hasExtraOptions(std::string_view name) {
    const auto *platform = find(name);
    return platform && platform->extraOptions;
}

}  // namespace kiki::native::linked
