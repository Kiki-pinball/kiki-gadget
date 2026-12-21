#pragma once
#include <windows.h>
#include <host_api/tools.hpp>
#include <cstring>
#include "EngineBuild.h"
#define KIKI_TEXT_RAW(x) #x
#define KIKI_TEXT(x) KIKI_TEXT_RAW(x)

namespace kiki::engine {
inline bool resolveTools(HMODULE library, spike::Tools& tools) {
    using GetId = decltype(&kiki_host_get_identity);
    using GetTools = decltype(&kiki_host_spike_tools);
    const auto getId = reinterpret_cast<GetId>(reinterpret_cast<void*>(
        GetProcAddress(library, KIKI_TEXT(kiki_host_get_identity))));
    const auto getTools = reinterpret_cast<GetTools>(reinterpret_cast<void*>(
        GetProcAddress(library, KIKI_TEXT(kiki_host_spike_tools))));
    kiki_host_identity id{};
    id.size = sizeof(id);
    id.abi = KIKI_HOST_ABI;
    return getId && getTools && !getId(&id) && id.build && id.library &&
        !std::strcmp(id.library, KIKI_ENGINE_NAME) && !std::strcmp(id.build, buildId) &&
        !getTools(&tools, sizeof(tools)) && tools.size == sizeof(tools) && tools.revision == 1;
}
}
#undef KIKI_TEXT
#undef KIKI_TEXT_RAW
