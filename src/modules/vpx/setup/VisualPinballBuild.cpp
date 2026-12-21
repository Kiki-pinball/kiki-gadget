#include "VisualPinballBuild.h"

namespace kiki::native::visual_pinball_update {
using namespace pipeline;
static std::wstring ascii(const std::string &text) { return {text.begin(),text.end()}; }

// Published betas can be downloaded without a GitHub account. Accept the
// editor-enabled Windows x64 build with the version and commit from its tag.
bool releaseBuild(const json::Value &list, const std::vector<uint64_t> &installed, VpxBuild &build) {
    build = {};
    if (!list.isArray()) return false;
    const auto pinned=publicHost();
    for (const auto &release : list.array()) {
        const auto *draft=release.find("draft"), *assets=release.find("assets");
        if (!draft || draft->boolean(true) || !assets || !assets->isArray()) continue;
        const auto tag=field(release,"tag_name");
        if (tag.rfind("v10.9.",0)!=0) continue;
        const auto name="VPinballX-"+tag.substr(1)+"-windows-x64-Release.zip";
        const auto version=drive_artifact::visualPinballVersion(name);
        if (!isSupportedVersion(version) || version<pinned.version || version<=build.candidate.version) continue;
        const auto url="https://github.com/vpinball/vpinball/releases/download/"+tag+"/"+name;
        VpxBuild next;
        for (const auto &asset : assets->array()) {
            if (field(asset,"name")!=name) continue;
            if (next.archive.id || !releaseArtifact(asset,url,next.archive)) return false;
        }
        if (!next.archive.id || !number(release,"id")) continue;
        next.run=number(release,"id");
        next.candidate={ascii(url),ascii(name),L"10.9."+std::to_wstring(version[2])+L"."+std::to_wstring(version[3]),version};
        next.comparison=compareVersion(installed,next.candidate);
        build=std::move(next);
    }
    return build.run!=0;
}

bool latestBuild(const std::vector<uint64_t> &installed, const std::filesystem::path &work,
                 const std::atomic<bool> &cancel, VpxBuild &build) {
    build={};
    if (!installed.empty() && !isSupportedVersion(installed)) return false;
    json::Value doc;
    if (!metadata(repository,"workflows/vpinball.yml/runs?branch=master&event=push&status=success&per_page=10",
                  work/"runs",doc,cancel)) {
        json::Value list;
        return releases(repository,list,cancel) && releaseBuild(list,installed,build);
    }
    const auto *runs = doc.find("workflow_runs");
    if (!runs || !runs->isArray()) return false;
    for (const auto &run : runs->array()) {
        const auto id = number(run,"id");
        const auto *head = run.find("head_repository");
        const auto revision = field(run,"head_sha");
        if (!id || !head || field(*head,"full_name")!=repository || !hex(revision,40) ||
            field(run,"head_branch")!="master" || field(run,"path")!=".github/workflows/vpinball.yml" ||
            field(run,"event")!="push" || field(run,"conclusion")!="success") continue;
        const auto key = std::to_string(id);
        json::Value assets;
        if (!metadata(repository,"runs/"+key+"/artifacts?per_page=100",work/key,assets,cancel)) return false;
        const auto *list = assets.find("artifacts");
        if (!list || !list->isArray()) return false;
        VpxBuild next;
        for (const auto &entry : list->array()) {
            const auto name = field(entry,"name");
            const auto version = drive_artifact::visualPinballVersion(name);
            if (!isSupportedVersion(version)) continue;
            const auto suffix = name.find("-windows-x64-Release.zip");
            const auto start = name.rfind('-',suffix-1)+1;
            if (revision.compare(0,suffix-start,name.substr(start,suffix-start))!=0 || next.run ||
                !artifact(assets,name,next.archive)) return false;
            const auto label = L"10.9."+std::to_wstring(version[2])+L"."+std::to_wstring(version[3]);
            next.candidate = {L"https://github.com/vpinball/vpinball/actions/runs/"+std::to_wstring(id),ascii(name),label,version};
            next.run = id;
            next.comparison = compareVersion(installed,next.candidate);
        }
        if (next.run) { build = std::move(next); return true; }
    }
    return false;
}
} // namespace kiki::native::visual_pinball_update
