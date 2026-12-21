#include "RuntimeUpdates.h"
#include "PipelineBuild.h"
#include "modules/updates/availability/UpdateAvailability.h"
#include "core/ProductEdition.h"
#include "FeedAccess.h"
#include "modules/vpx/setup/VpxPackageChannel.h"
#ifdef KIKI_PREVIEW_UPDATES
#include "modules/updates/policy/ReleaseVersion.h"
#endif
#include <fstream>

namespace kiki::native::runtime_updates {
#ifndef KIKI_RUNTIME_FEED
#define KIKI_RUNTIME_FEED L""
#endif

bool hasPrivateFeed() { return KIKI_RUNTIME_FEED[0]!=0; }

std::wstring feedFor(const std::wstring &configured, bool publicRelease) {
    // An edition without public updates has no feed, saved or built in.
    if (!feed_access::permitted()) return {};
    // Older installs may have saved the public default before the first
    // public release. Preserve explicit alternatives, including pinned URLs.
    if (!configured.empty() && !isPublicFeed(configured)) return configured;
    if (!publicRelease && hasPrivateFeed()) return KIKI_RUNTIME_FEED;
    return publicFeed;
}

std::wstring setupFeed(const std::wstring &configured) {
    if (!feed_access::permitted()) return {};
    const auto fallback = feedFor(configured, false);
    if (!hasPrivateFeed() || !pipeline::installedRun() || fallback == publicFeed ||
        (!configured.empty() && !isPublicFeed(configured))) return fallback;

    // A private numbered build follows the same release selection rules during
    // setup as it does on Check for Updates. No app archive is downloaded.
    pipeline::Build build;
    const std::atomic<bool> cancel{false};
    bool published = pipeline::latestPublicBuild(pipeline::Edition::Gadget, build, cancel);
    if (published) {
        const auto against = pipeline::standing(build);
        published = against == pipeline::Standing::Current || against == pipeline::Standing::Newer;
    }
    return feedFor(configured, published);
}

bool needsMatchingRuntime(const std::filesystem::path &root) {
    if (!product::edition.publicUpdates || root.empty()) return false;
    std::ifstream channel(root / "KIKI_CHANNEL");
    std::string name, extra;
    if (!(channel >> name) || name != product::edition.channel || (channel >> extra)) return false;
    std::ifstream input(root / "runtime-source.json", std::ios::binary);
    if (!input) return false;
    std::string source(128 * 1024 + 1, '\0');
    input.read(source.data(), static_cast<std::streamsize>(source.size()));
    if (!input.eof() || input.bad()) return false;
    source.resize(static_cast<size_t>(input.gcount()));
    json::Value doc;
    if (!json::parse(source, &doc) || !doc.isObject()) return false;
    const auto *id = doc.find("build_id");
    // A development DLL can replace the release DLL while the old metadata
    // remains. A stale description must not trigger a replacement prompt.
    return id && id->isString() && pipeline::hex(id->string(), 64) && id->string() != engine::buildId &&
           vpx_package_source::acceptsRuntimeSource(source, pipeline::hash(root / product::wideRuntime), id->string());
}

static std::string normalized(std::string name) {
    std::replace(name.begin(),name.end(),'\\','/');
    if (name.rfind("./",0)==0) name.erase(0,2);
    std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return std::tolower(c);});
    return name;
}

Status compare(const std::filesystem::path &root, const update::Contract &contract, bool manual,
               const std::wstring &appVersion, Receipt &installed) {
    // Background checks read the receipt and check DLL presence. On review
    // also hash the DLLs, which can have been replaced outside Gadget.
    std::ifstream receipt(root/"SHA256SUMS");
    installed.clear();
    for (std::string line; std::getline(receipt,line);) {
        const auto start=line.find_first_not_of(" \t*",64);
        if (start==std::string::npos || !std::isspace(static_cast<unsigned char>(line[64]))) continue;
        auto digest=normalized(line.substr(0,64));
        if (pipeline::hex(digest,64)) installed[normalized(line.substr(start))]=digest;
    }
    if (installed.empty() || receipt.bad()) return Status::Unavailable;
#ifdef KIKI_PREVIEW_UPDATES
    const bool recorded=installed.count(kiki::product::runtime) && installed.count(kiki::product::edition.plugin);
    bool intact=recorded;
#endif
    bool runtime=false, plugin=false, changed=false;
    for (const auto &file : contract.vpxPackageFiles) {
        const auto name=normalized(file.name);
        if (!update_availability::comparePackageFile(name)) continue;
        const bool runtimeFile=name==kiki::product::runtime, pluginFile=name==kiki::product::edition.plugin;
        if (runtimeFile) runtime=true;
        if (pluginFile) plugin=true;
        // A receipt survives a deleted DLL. A background check only needs
        // to stat the pair to notice that it is incomplete.
        std::error_code missing;
        if ((runtimeFile || pluginFile) && !manual && !std::filesystem::is_regular_file(root/name,missing)) {
            changed=true;
#ifdef KIKI_PREVIEW_UPDATES
            intact=false;
#endif
        }
        if (manual && (runtimeFile || pluginFile)) {
            const auto digest=pipeline::hash(root/name);
#ifdef KIKI_PREVIEW_UPDATES
            intact=intact && installed[name]==digest;
#endif
            installed[name]=digest;
        }
        if (installed[name]!=file.sha256) changed=true;
    }
    if (!runtime || !plugin) return Status::Unavailable;
    if (!changed) return Status::Current;
#ifdef KIKI_PREVIEW_UPDATES
    // Keep an intact preview pair when rehearsing this or an older release.
    const auto order=update_policy::compareReleaseVersions(
        std::wstring(contract.releaseVersion.begin(),contract.releaseVersion.end()),appVersion);
    const auto meta=root/"runtime-source.json";
    const auto entry=installed.find("runtime-source.json");
    std::error_code ec;
    if ((order==update_policy::VersionOrder::Equal || order==update_policy::VersionOrder::Lower) &&
        entry!=installed.end() && intact && std::filesystem::file_size(meta,ec)<=65536 && !ec &&
        pipeline::hash(meta)==entry->second) {
        std::ifstream stream(meta,std::ios::binary);
        const std::string bytes(std::istreambuf_iterator<char>(stream),{});
        json::Value doc;
        if (json::parse(bytes,&doc) && doc.find("local_preview") && doc.find("local_preview")->boolean())
            return Status::LocalPreview;
    }
#endif
    return update_availability::newerGadget(std::wstring(contract.minimumGadgetVersion.begin(),contract.minimumGadgetVersion.end()),appVersion)
        ? Status::NeedsApp : Status::Update;
}
} // namespace kiki::native::runtime_updates
