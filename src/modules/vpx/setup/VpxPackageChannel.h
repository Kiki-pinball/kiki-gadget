#pragma once

#include "../../../core/SignedUpdateContract.h"
#include "../../../core/Json.h"
#include "../../../core/ProductEdition.h"
#include <kiki_host_catalog.h>
// The runtime build this host was compiled for, from the engine's include path.
#include "EngineBuild.h"

namespace kiki::native::vpx_package_source {

enum class Channel { Stable, Development };

// Signed downloads must identify the actual staged runtime. Installed local
// builds are inspected separately and do not require release metadata.
inline bool acceptsRuntimeSource(std::string_view source, std::string_view digest,
                                 std::string_view hostBuild = kiki::engine::buildId) {
    json::Value root;
    if (digest.size() != 64 || !json::parse(source, &root) || !root.isObject()) return false;
    const auto *abi = root.find("runtime_abi");
    const auto *frontends = root.find("frontends");
    const auto *files = root.find("files");
    const auto *preview = root.find("local_preview");
    const auto *runtime = files ? files->find(kiki::product::runtime) : nullptr;
    const auto *identity = root.find("build_id");
    const auto *channel = root.find("channel");
    return abi && abi->isNumber() && abi->numberToken() == std::to_string(KIKI_HOST_ABI) &&
           !hostBuild.empty() && identity && identity->isString() && identity->string() == hostBuild &&
           channel && channel->isString() && channel->string() == kiki::product::edition.channel &&
           frontends && frontends->isString() && frontends->string() == kiki::product::frontends &&
           (!preview || (preview->isBoolean() && !preview->boolean())) &&
           !root.find("local_inventory_sha256") && !root.find("local_changes_sha256") &&
           !root.find("local_changes") && runtime && files->object().size() == 1 &&
           runtime->isString() && runtime->string() == digest;
}

inline const update::File *selectedPackage(const update::Contract &contract,
                                           Channel channel) {
    if (channel == Channel::Stable && contract.machinePackage) return &*contract.machinePackage;
    const auto &package = channel == Channel::Development
        ? contract.developmentVpxPackage : contract.vpxPackage;
    return package ? &*package : nullptr;
}

inline const wchar_t *channelName(Channel channel) {
    return channel == Channel::Development ? L"development" : L"stable";
}

}  // namespace kiki::native::vpx_package_source
