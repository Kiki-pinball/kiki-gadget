#include "PublicRelease.h"
#ifdef KIKI_KIT_UPDATES
#include "KitUpdate.h"
#include "modules/updates/policy/ReleaseVersion.h"
#endif
#include "Platform.h"
#include "Progress.h"
#include "Strings.h"
#include "platform/ImportFile.h"
#include "core/Json.h"
#include <charconv>

namespace kiki::lite {
using namespace native;
namespace {
constexpr auto endpoint = "https://api.github.com/repos/Kiki-pinball/kiki/releases/latest";
constexpr auto downloadsRoot = "https://github.com/Kiki-pinball/kiki/releases/download/";
std::string field(const json::Value &v,const char *name) {
    auto value = v.find(name);
    return value && value->isString() ? value->string() : "";
}
bool safe(const std::string &part) {
    return !part.empty() && part.front() != '.' &&
           part.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-+") == std::string::npos;
}
}

// Accept exactly one matching asset from the project home. Keep the tag,
// size and digest fixed between review and installation.
bool parseRelease(const std::string &body, ReleaseAsset &result) {
    result = {};
    json::Value doc;
    if (!json::parse(body,&doc,nullptr,metadataLimit) || !doc.isObject()) return false;
    const auto tag = field(doc,"tag_name");
    const auto *assets = doc.find("assets");
    if (!assets || !assets->isArray() || !safe(tag)) return false;
    for (const auto key : {"draft","prerelease"})
        if (!doc.find(key) || doc.find(key)->boolean(true)) return false;
#ifdef KIKI_KIT_UPDATES
    if (!tag.starts_with('v') || !update_policy::validReleaseVersion(tag.substr(1))) return false;
#endif
    ReleaseAsset candidate;
    for (const auto &asset : assets->array()) {
        const auto name = field(asset,"name");
#if defined(KIKI_KIT_UPDATES)
        if (name != kit::archiveName()) continue;
#elif defined(__linux__) && defined(__x86_64__)
        if (!name.starts_with("kiki-vpx-plugin-linux-x64-") || !name.ends_with(".tar.gz")) continue;
#else
        continue;
#endif
        const auto url = field(asset,"browser_download_url");
        const auto digest = field(asset,"digest");
        const auto *size = asset.find("size");
        if (!candidate.name.empty() || !safe(name) || name.find("debug") != std::string::npos ||
            field(asset,"state") != "uploaded" || url != downloadsRoot + tag + "/" + name ||
            !digest.starts_with("sha256:") || digest.size() != 71 ||
            digest.find_first_not_of("0123456789abcdef",7) != std::string::npos ||
            !size || !size->isNumber()) return false;
        const auto &n = size->numberToken();
        uint64_t bytes = 0;
        const auto parsed = std::from_chars(n.data(),n.data()+n.size(),bytes);
        if (parsed.ec != std::errc{} || parsed.ptr != n.data()+n.size() ||
            bytes == 0 || bytes > 268435456) return false;
        candidate = {name,url,digest.substr(7),bytes,tag.substr(1)};
    }
    result = std::move(candidate);
    return !result.name.empty();
}

bool latestPublicRelease(UpdateOffer &offer, Task &task, std::wstring &error) {
    std::string body;
    const bool ok = platform::publicMetadata(endpoint,body);
    if (task.cancelled) { error = strings::cancelled; return false; }
    if (!ok) { error = strings::releaseUnavailable; return false; }
    ReleaseAsset asset;
    if (!parseRelease(body,asset)) { error = strings::noRelease; return false; }
#ifdef KIKI_KIT_UPDATES
    return kit::prepareOffer(asset, offer, error);
#else
    offer.label = asset.name;
    offer.stage = [asset](const fs::path &work,fs::path &root,Task &job,std::wstring &why) {
        const auto archive = work / asset.name;
        root = work / "package";
        if (job.cancelled) { why = strings::cancelled; return false; }
        if (!platform::publicPackage(asset,archive,job,why)) return false;
        return platform::unpackBundledTar(archive,root,job,why);
    };
    return true;
#endif
}
} // namespace kiki::lite
