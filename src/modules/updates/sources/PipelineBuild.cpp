#include "PipelineBuild.h"
#include "modules/game_import/package/Package.h"
#include "modules/updates/download/Download.h"
#include "core/ProductEdition.h"
#include "core/GadgetVersion.h"
#include <windows.h>
#include <charconv>
#include <fstream>
#include <set>
#include "modules/game_import/archive/zip/Zip.h"
#include "GithubCli.h"

namespace kiki::native::pipeline {
constexpr size_t metadataLimit = 2 * 1024 * 1024;
static std::wstring ascii(std::string_view s) { return {s.begin(),s.end()}; }
static bool fetch(const char *source, const std::string &endpoint, const fs::path &file, uint64_t maximum,
                  const std::atomic<bool> &cancel, const std::function<void(uint64_t)> &received={}) {
    uint64_t previous=0;
    return !cancel && github_cli::api(ascii(source)+L"/actions/"+ascii(endpoint),false,file,maximum,
        [&](uint64_t bytes) {
            if (received && previous!=bytes) received(bytes);
            previous=bytes;
            return !cancel;
        });
}

bool metadata(const char *source, const std::string &endpoint, const fs::path &file, json::Value &doc, const std::atomic<bool> &cancel) {
    if (!fetch(source,endpoint,file,metadataLimit,cancel)) return false;
    std::ifstream input(file,std::ios::binary);
    std::string bytes(std::istreambuf_iterator<char>(input),{});
    return json::parse(bytes,&doc,nullptr,metadataLimit);
}
bool artifact(const json::Value &doc, const std::string &name, Artifact &item, bool optional) {
    const auto *assets = doc.find("artifacts");
    if (!assets || !assets->isArray() || number(doc,"total_count")!=assets->array().size()) return false;
    for (const auto &entry : assets->array()) {
        const auto label = field(entry,"name");
        if (label!=name && label!=name+".zip") continue;
        const auto digest = field(entry,"digest");
        const auto *expired = entry.find("expired");
        if (item.id || !expired || expired->boolean(true) || digest.compare(0,7,"sha256:")!=0 ||
            !hex(digest.substr(7),64)) return false;
        item = {number(entry,"id"),number(entry,"size_in_bytes"),digest.substr(7),{}};
        if (!item.id || !item.bytes || item.bytes>limit) return false;
    }
    return optional || item.id!=0;
}
std::string hash(const fs::path &path) {
    package::FileDigests digests;
    const auto flags = GetFileAttributesW(path.c_str());
    if (flags==INVALID_FILE_ATTRIBUTES || (flags & (FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) ||
        !package::hashFile(path.wstring(),&digests,nullptr)) return {};
    return digests.sha256;
}

bool download(const char *source, const Artifact &item, const fs::path &path,
              const std::atomic<bool> &cancel, const Progress &received,
              const std::function<void()> &verifying) {
    if (!item.url.empty()) {
        std::wstring error;
        return !cancel && downloadVerifiedFile(item.url,path.wstring(),item.bytes,item.sha,&error,
            [&](uint64_t n){if (received) received(n); return !cancel;},verifying) && !cancel;
    }
    std::error_code ec;
    if (!item.id || !item.bytes || item.bytes>limit ||
        !fetch(source,"artifacts/"+std::to_string(item.id)+"/zip",path,item.bytes,cancel,received) ||
        fs::file_size(path,ec)!=item.bytes || ec || cancel) return false;
    if (verifying) verifying();
    return !cancel && hash(path)==item.sha && !cancel;
}

#ifndef KIKI_BUILD_ORIGIN
#define KIKI_BUILD_ORIGIN L""
#endif
static const std::wstring origin = KIKI_BUILD_ORIGIN;
bool releaseChecksEnabled() {
#ifdef KIKI_PREVIEW_UPDATES
    return true;
#else
    return installedRun()!=0;
#endif
}
bool configured() { return releaseChecksEnabled() || !origin.empty(); }

uint64_t installedRun() {
#ifdef GADGET_ACTION_RUN
    return GADGET_ACTION_RUN;
#else
    return 0;
#endif
}

std::string installedVersion() {
#ifdef KIKI_GADGET_VERSION
    return KIKI_GADGET_VERSION;
#else
    return {};
#endif
}

Standing standing(const Build &build) { return standing(build,installedRun(),installedVersion()); }

bool releases(const char *repository, json::Value &list, const std::atomic<bool> &cancel) {
    std::string body;
    std::wstring error;
    return !cancel && downloadHttpsBytes(L"https://api.github.com/repos/"+ascii(repository)+
        L"/releases?per_page=10",metadataLimit,&body,&error) && !cancel &&
        json::parse(body,&list,nullptr,metadataLimit) && list.isArray();
}

// The feed supplies identity and digests only. Never follow a download URL
// supplied by the manifest, or confuse the two same-named Windows EXEs.
bool parseManifest(const std::string &body, Edition edition, Build &build) {
    build = {};
    json::Value doc;
    if (!json::parse(body,&doc,nullptr,metadataLimit) || !doc.isObject() ||
        number(doc,"schema")!=1 || field(doc,"repository")!=repo) return false;
    Build next;
    next.id=number(doc,"run_id");
    next.number=number(doc,"run_number");
    next.revision=field(doc,"revision");
    const auto files=doc.find("files");
    if (!next.id || !next.number || !hex(next.revision,40) || !files || !files->isArray()) return false;
#ifdef GADGET_ACTION_RUN
    if (next.number<GADGET_ACTION_RUN) return false;
#endif
    const std::string name=edition==Edition::Lite ? "Kiki-Gadget-Lite-Windows-x64.zip" : "Kiki-Gadget-Windows-x64.zip";
    for (const auto &entry:files->array()) {
        if (field(entry,"name")!=name) continue;
        if (next.app.id) return false;
        auto &app=next.app;
        app.id=next.id;
        app.bytes=number(entry,"bytes");
        app.sha=field(entry,"sha256");
        if (!app.bytes || app.bytes>limit || !hex(app.sha,64)) return false;
        app.url=origin+L"/builds/"+std::to_wstring(next.id)+L"/"+ascii(app.sha)+L"/"+ascii(name);
    }
    if (!next.app.id) return false;
    build=next;
    return true;
}

bool validGadgetArchive(const fs::path &archive) {
    std::vector<zip::ArchiveMember> members;
    if(!zip::inspectArchive(archive.wstring(),&members,nullptr)) return false;
    std::set<std::string> required{"kiki-gadget.exe","README.txt","licenses/THIRD_PARTY_COMPONENTS-kiki-gadget.md"};
    for(const auto &m:members)
        if(m.directory || m.symbolicLink || !m.uncompressedBytes || m.uncompressedBytes>limit ||
           !required.erase(m.name)) return false;
    return required.empty();
}

bool latestPublicBuild(Edition edition, Build &build, const std::atomic<bool> &cancel) {
    // An edition without public updates must never install a public release over itself.
    json::Value list;
    return kiki::product::edition.publicUpdates && releaseChecksEnabled() && releases("Kiki-pinball/kiki",list,cancel) && publicBuild(list,edition,build);
}

bool latest(Edition edition, Build &build, const fs::path &work, const std::atomic<bool> &cancel, bool useFeed) {
    build = {};
    // No public release, feed, fallback origin or artifact for such an edition.
    if (!kiki::product::edition.publicUpdates) return false;
    if (useFeed && configured()) {
        Build published;
        if (latestPublicBuild(edition,published,cancel)) {
            const auto against=standing(published);
            if (cancel || against==Standing::Unknown) return false;
            if (against==Standing::Older) {
#ifdef KIKI_PREVIEW_UPDATES
                // An unpublished preview can be ahead of the feed. Retain
                // the comparison result without making a downgrade downloadable.
                published.app={};
                published.support={};
#else
                return false;
#endif
            }
            build=std::move(published);
            return true;
        }
        if (origin.empty()) return false;
        std::string body;
        std::wstring error;
        return !cancel && downloadHttpsBytes(origin+L"/latest.json",metadataLimit,&body,&error) &&
               !cancel && parseManifest(body,edition,build);
    }
    json::Value doc;
    if (!metadata(repo,"workflows/build.yml/runs?branch=main&event=workflow_dispatch&status=success&per_page=1",
                  work/"runs",doc,cancel)) return false;
    const auto *runs = doc.find("workflow_runs");
    if (runs && runs->isArray() && runs->array().empty()) {
        build.noRuns=true;
        return false;
    }
    if (!runs || !runs->isArray() || runs->array().size()!=1) return false;
    const auto &run = runs->array().front();
    const auto *head = run.find("head_repository");
    Build next;
    next.id = number(run,"id");
    next.number = number(run,"run_number");
    next.revision = field(run,"head_sha");
    if (!next.id || !next.number || !hex(next.revision,40) || !head || field(*head,"full_name")!=repo ||
        field(run,"head_branch")!="main" || field(run,"path")!=".github/workflows/build.yml" ||
        field(run,"event")!="workflow_dispatch" || field(run,"conclusion")!="success") return false;
#ifdef GADGET_ACTION_RUN
    if (next.number<GADGET_ACTION_RUN) return false;
#endif
    if (!metadata(repo,"runs/"+std::to_string(next.id)+"/artifacts",work/"assets",doc,cancel) ||
        !artifact(doc,edition==Edition::Gadget ? "Kiki-Gadget-Windows-x64" : "Kiki-Gadget-Lite-Windows-x64",next.app) ||
        (edition==Edition::Lite && !artifact(doc,"Kiki-Support-Windows-x64",next.support,true)) || next.app.id==next.support.id) return false;
    build = next;
    return true;
}
} // namespace kiki::native::pipeline
