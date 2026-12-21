// The public project releases as an installed Gadget reads them: which
// release offers the requested Windows edition, and how a build compares with the
// running copy. No network or file access here.
#include "PipelineBuild.h"
#include "modules/updates/policy/ReleaseVersion.h"

namespace kiki::native::pipeline {
std::string field(const json::Value &value, const char *key) {
    const auto *v = value.find(key);
    return v && v->isString() ? v->string() : "";
}
uint64_t number(const json::Value &value, const char *key) {
    const auto *v = value.find(key);
    uint64_t n{};
    return v && v->unsignedInteger(&n) ? n : 0;
}
bool hex(const std::string &value, size_t length) {
    return value.size()==length && value.find_first_not_of("0123456789abcdef")==std::string::npos;
}

bool releaseArtifact(const json::Value &asset, const std::string &expectedUrl, Artifact &item) {
    const auto digest = field(asset,"digest");
    const auto bytes = number(asset,"size");
    const auto id = number(asset,"id");
    if (!id || !bytes || bytes>limit || field(asset,"state")!="uploaded" ||
        field(asset,"browser_download_url")!=expectedUrl || digest.compare(0,7,"sha256:")!=0 ||
        !hex(digest.substr(7),64)) return false;
    item = {id,bytes,digest.substr(7),std::wstring(expectedUrl.begin(),expectedUrl.end())};
    return true;
}

std::string publicAssetName(Edition edition) {
    return edition==Edition::Lite ? "kiki-gadget-lite.exe" : "kiki-gadget.exe";
}

// Full can ship on its own after Windows Lite retires. Validate both files
// whenever a legacy pair is present. A damaged release still blocks fallback
// unless a newer intact release replaces it. Plugin-only releases are independent.
bool publicBuild(const json::Value &list, Edition edition, Build &build) {
    using update_policy::VersionOrder;
    build = {};
    if (!list.isArray()) return false;
    update_policy::ReleaseVersion newest, damaged;
    bool anyDamaged=false;
    for (const auto &release : list.array()) {
        const auto *draft=release.find("draft"), *preview=release.find("prerelease"), *assets=release.find("assets");
        if (!draft || draft->boolean(true) || !preview || preview->boolean(true) ||
            !assets || !assets->isArray()) continue;
        const auto tag=field(release,"tag_name");
        update_policy::ReleaseVersion version;
        if (tag.size()<2 || tag.size()>33 || tag.front()!='v' ||
            !update_policy::parseReleaseVersion(std::string_view(tag).substr(1),&version)) continue;
        const auto root="https://github.com/Kiki-pinball/kiki/releases/download/"+tag+"/";
        const auto fullName=publicAssetName(Edition::Gadget);
        const auto liteName=publicAssetName(Edition::Lite);
        Artifact full,lite;
        bool attached=false, intact=true;
        for (const auto &asset : assets->array()) {
            const auto name=field(asset,"name");
            const bool isLite=name==liteName;
            if (!isLite && name!=fullName) continue;
            auto &file=isLite ? lite : full;
            intact=intact && !file.id && releaseArtifact(asset,root+name,file);
            attached=true;
        }
        if (!attached) continue;
        const bool duplicate = lite.id && (full.id==lite.id || full.sha==lite.sha);
        if (!intact || !full.id || (edition==Edition::Lite && !lite.id) || duplicate || !number(release,"id")) {
            if (!anyDamaged || update_policy::compareReleaseVersions(version,damaged)==VersionOrder::Higher)
                damaged=version;
            anyDamaged=true;
            continue;
        }
        if (build.id && update_policy::compareReleaseVersions(version,newest)!=VersionOrder::Higher) continue;
        newest=version;
        build={};
        build.id=number(release,"id");
        build.version=tag.substr(1);
        build.app=edition==Edition::Lite ? lite : full;
        build.releasePage="https://github.com/Kiki-pinball/kiki/releases/tag/"+tag;
    }
    if (anyDamaged && (!build.id || update_policy::compareReleaseVersions(damaged,newest)!=VersionOrder::Lower))
        build={};
    return build.id!=0;
}

Standing standing(const Build &build, uint64_t installedNumber, const std::string &installedVersion) {
    if (!build.id) return Standing::Unknown;
    if (!build.version.empty()) {
        using update_policy::VersionOrder;
        switch (update_policy::compareReleaseVersions(std::string_view(build.version),
                                                      std::string_view(installedVersion))) {
        case VersionOrder::Higher: return Standing::Newer;
        case VersionOrder::Equal: return Standing::Current;
        case VersionOrder::Lower: return Standing::Older;
        default: return Standing::Unknown;
        }
    }
    if (!build.number) return Standing::Unknown;
    return build.number>installedNumber ? Standing::Newer :
           build.number==installedNumber ? Standing::Current : Standing::Older;
}

std::string buildLabel(const Build &build) {
    return build.version.empty() ? "#"+std::to_string(build.number) : build.version;
}
} // namespace kiki::native::pipeline
