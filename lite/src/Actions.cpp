#include "Actions.h"
#include "Preferences.h"
#include "Platform.h"
#include "PublicRelease.h"
#include "VpxProgress.h"
#include "core/Json.h"
#include "modules/game_import/archive/zip/Zip.h"
#include "modules/game_import/package/Package.h"
#include <windows.h>
#include <fstream>

namespace kiki::lite::actions {
using namespace native;
namespace {
using namespace native::pipeline;
bool getFile(const char *source, const Artifact &item, const fs::path &path, Task &task,
             unsigned start, unsigned end, const std::wstring &label, const std::wstring &filename) {
    const auto progressForFile=[&](uint64_t done) {
        task.report(progress::span(start,end-1,done,item.bytes),label,
                    progress::bytes(done,item.bytes)+L"  \u00b7  "+filename);
    };
    progressForFile(0);
    return pipeline::download(source,item,path,task.cancelled,progressForFile,
        [&]{task.report(end,strings::verifyingFile,filename);});
}
fs::path backupPath(const fs::path &app,const std::wstring &digest) {
    return app.wstring()+L"."+digest+L".previous";
}
} // namespace

Availability availability(const Build &build) {
    if (!build.id || (!build.number && build.version.empty())) return Availability::Unavailable;
    if (!pipeline::releaseChecksEnabled()) return Availability::Local;
    return pipeline::standing(build) == pipeline::Standing::Newer ? Availability::Update : Availability::Current;
}

std::string buildTitle(const Build &build) {
    return build.version.empty() ? strings::actionsBuild+std::to_string(build.number)
                                 : strings::actionsVersion+build.version;
}

bool check(Build &build, Task &task, std::wstring &error, bool useFeed) {
    build = {};
    Staging work;
    if (!work.begin(fs::temp_directory_path(),error)) return false;
    error = strings::actionsUnavailable;
    task.report(0,strings::actionsLookup);
    if (!pipeline::latest(pipeline::Edition::Lite,build,work.path(),task.cancelled,useFeed)) {
        if (build.noRuns) error=strings::noLiteRun;
        return false;
    }
    error.clear();
    return true;
}

namespace vpx = native::visual_pinball_update;
bool checkVpx(VpxBuild &build, const Installation &host, Task &task) {
    build = {};
    const auto installed = platform::version(host.executable);
    if (!host.executable.empty() && !vpx::isSupportedVersion(installed)) return false;
    Staging work;
    std::wstring error;
    if (!work.begin(fs::temp_directory_path(),error)) return false;
    task.report(host.executable.empty() ? 1 : 55,strings::vpxChecking);
    return vpx::latestBuild(installed,work.path(),task.cancelled,build);
}

static bool downloadVpx(const VpxBuild &build, const fs::path &archive, Task &task, std::wstring &error) {
    if (!getFile(vpx::repository,build.archive,archive,task,5,63,strings::vpxDownloading,build.candidate.fileName)) {
        error = strings::vpxDownloadFailed;
        return false;
    }
    std::vector<zip::ArchiveMember> members;
    if (!zip::inspectArchive(archive.wstring(),&members,&error) || !vpx::validateArchive(members,&error))
        return false;
    return true;
}

bool stageLatestVpx(const fs::path &work, const fs::path &destination, std::wstring &expected,
                    Task &task, std::wstring &error) {
    VpxBuild build;
    const auto archive = work/"vpx.zip";
    if (!checkVpx(build,{},task) || !downloadVpx(build,archive,task,error)) {
        if (task.cancelled) { error = strings::cancelled; return false; }
        task.offerPinnedHost = true;
        error = strings::vpxFallback;
        return false;
    }
    expected = build.candidate.versionLabel;
    bool created = false;
    std::wstring executable;
    return vpx::installIntoNewDirectory(archive.wstring(),build.candidate,destination.wstring(),{},
                                        &task.cancelled,&executable,&created,&error,false,vpxProgress(task));
}

bool updateVpx(VpxBuild &build, Installation &host, Task &task, std::wstring &error) {
    // Recheck the selected installation at both ends of the download.
    std::wstring root;
    const auto eligible = [&] {
        const auto installed = platform::version(host.executable);
        return build.run && vpx::isSupportedVersion(installed) &&
               vpx::compareVersion(installed,build.candidate)==vpx::RevisionComparison::Older &&
               vpx::existingInstallationRoot(host.executable.wstring(),&root,&error) &&
               fs::path(root)/"plugins"==host.plugins;
    };
    error = strings::vpxNoUpdate;
    if (!eligible()) return false;
    Staging work;
    if (!work.begin(fs::temp_directory_path(),error)) return false;
    const auto archive = work.path()/"vpx.zip";
    if (!downloadVpx(build,archive,task,error)) return false;
    error = strings::vpxNoUpdate;
    if (!eligible()) return false;
    std::wstring executable;
    if (!vpx::installOverExisting(archive.wstring(),build.candidate,root,work.path().wstring(),{},
                                  &task.cancelled,&executable,&error,vpxProgress(task,true))) return false;
    task.report(98,strings::checkingVpx,executable);
    Installation updated;
    if (!inspectHost(host.executable,updated,error)) return false;
    updated.tables = host.tables;
    host = std::move(updated);
    build.comparison = vpx::RevisionComparison::Current;
    return true;
}

bool download(const Build &build, Download &files, Task &task, std::wstring &error) {
    const auto status = availability(build);
    if (status == Availability::Current || status == Availability::Unavailable) {
        error = status == Availability::Current ? strings::actionsNoUpdate : strings::actionsUnavailable;
        return false;
    }
    const auto app = executablePath();
    if (!files.work.begin(app.parent_path(),error)) return false;
    const auto &root = files.work.path();
    const bool release = !build.version.empty();
    const auto filename = release ? wide(pipeline::publicAssetName(pipeline::Edition::Lite))
                                  : L"Kiki-Gadget-Lite-Windows-x64.zip";
    const auto payload = root / (release ? filename : L"lite.zip");
    if (build.support.id) files.package = root/"support.zip";
    error = strings::actionsCheckFailed;
    if (!getFile(repo,build.app,payload,task,5,build.support.id ? 50 : 88,strings::actionsFile,filename) ||
        (build.support.id && !getFile(repo,build.support,files.package,task,52,88,strings::actionsZip,L"Kiki-Support-Windows-x64.zip")) ||
        !task.report(90,strings::verifyingPackage)) return false;
    if (release) {
        files.application = payload;
        files.sha = build.app.sha;
        if (files.sha.empty() || hash(payload) != files.sha) return false;
    } else {
        // Numbered CI artifacts still wrap the application in a ZIP.
        constexpr auto member = "kiki-gadget.exe";
        std::vector<zip::ArchiveMember> members;
        if (!zip::inspectArchive(payload.wstring(),&members,nullptr) || members.size()!=1 ||
            members[0].name!=member || members[0].symbolicLink || members[0].directory ||
            members[0].uncompressedBytes>limit ||
            !zip::extractNamedMember(payload.wstring(),member,(root/member).wstring())) return false;
        files.application = root/member;
        files.sha = hash(files.application);
    }
    if (files.sha.empty() || task.cancelled) return false;
    files.current = files.sha == hash(app);
    error.clear();
    return true;
}

UpdateOffer packageOffer(const Build &build, const Download &files) {
    auto offer = localUpdate(files.package);
    return {buildTitle(build),
            [path=files.package,sha=build.support.sha,stage=offer.stage]
            (const fs::path &work,fs::path &root,Task &task,std::wstring &error) {
        if (hash(path)!=sha) { error = strings::actionsCheckFailed; return false; }
        return stage(work,root,task,error);
    }};
}

// Windows permits renaming a running image. Leave the original intact
// until the verified replacement starts, then let the new process retire it.
bool restart(const Download &files, std::wstring &error) {
    const auto app = executablePath();
    const auto old = hash(app);
    error = strings::actionsRestartFailed;
    if (files.current || old.empty() || files.sha.empty() || old==files.sha ||
        hash(files.application)!=files.sha || app.parent_path()!=files.work.path().parent_path()) return false;
    const auto backup = backupPath(app,wide(old));
    if (!MoveFileW(app.c_str(),backup.c_str())) return false;
    if (MoveFileW(files.application.c_str(),app.c_str())) {
        STARTUPINFOW startup{};
        startup.cb = sizeof startup;
        PROCESS_INFORMATION info{};
        auto command = L"\"" + app.wstring() + L"\" --after-lite-update " + wide(old);
        if (hash(app)==files.sha &&
            CreateProcessW(app.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                           nullptr,app.parent_path().c_str(),&startup,&info)) {
            CloseHandle(info.hThread);
            CloseHandle(info.hProcess);
            error.clear();
            return true;
        }
        MoveFileW(app.c_str(),files.application.c_str());
    }
    if (!MoveFileW(backup.c_str(),app.c_str())) error = strings::actionsRollbackFailed+backup.wstring();
    return false;
}

void finishRestart(const std::wstring &previousHash) {
    if (previousHash.size()!=64 || previousHash.find_first_not_of(L"0123456789abcdef")!=std::wstring::npos) return;
    const auto old = backupPath(executablePath(),previousHash);
    if (hash(old)!=utf8(previousHash)) return;
    for (int i=0; i<100; ++i) {
        if (DeleteFileW(old.c_str())) break;
        const auto error = GetLastError();
        if (error!=ERROR_ACCESS_DENIED && error!=ERROR_SHARING_VIOLATION) break;
        Sleep(50);
    }
}
} // namespace kiki::lite::actions
