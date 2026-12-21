#pragma once
#include "core/Json.h"
#include <iterator>
#include <kiki_host_catalog.h>
#include <string_view>
// The runtime build this host was compiled for, from the engine's include path.
#include "EngineBuild.h"

namespace kiki::native::remote::detail {
inline constexpr int kCompiledProtocol = 4;

inline bool matchesProfile(std::string_view system, std::string_view profile) {
    struct Pair { std::string_view system, profile; };
    static constexpr Pair pairs[] = {
#include <kiki_profile_pairs.inc>
    };
    static_assert(std::size(pairs) > 0);
    for (const auto &pair : pairs)
        if (pair.system == system && pair.profile == profile) return true;
    return false;
}

// Attachment to a running session does not load a local DLL. Bind it to
// the same generated catalog and host identity as standalone play.
inline bool matchesSession(const json::Value &message) {
    const auto text = [&](const char *name) -> std::string_view {
        const auto *field = message.find(name);
        if (!field || !field->isString()) return {};
        return field->string();
    };
    const auto *abi = message.find("runtime_abi");
    const auto *protocol = message.find("proto");
    uint64_t number = 0;
    return protocol && protocol->unsignedInteger(&number) && number == kCompiledProtocol &&
        abi && abi->unsignedInteger(&number) && number == KIKI_HOST_ABI &&
        text("library") == KIKI_ENGINE_NAME && text("build_id") == kiki::engine::buildId &&
        matchesProfile(text("system"), text("profile"));
}
}
