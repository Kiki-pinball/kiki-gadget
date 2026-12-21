#pragma once
#include "Staging.h"
#include "modules/updates/sources/RuntimeUpdates.h"
#include "modules/updates/sources/PipelineBuild.h"
#include "Strings.h"
#include "modules/vpx/setup/VisualPinballBuild.h"

namespace kiki::lite::actions {
inline std::string page(uint64_t run) {
    const std::string root = strings::liteActionsUrl;
    return run ? root+"/runs/"+std::to_string(run) : root;
}
using native::pipeline::Artifact;
using native::pipeline::Build;
inline std::string page(const Build &build) {
    return build.releasePage.empty() ? page(build.id) : build.releasePage;
}
enum class Availability { Unavailable, Current, Update, Local };
Availability availability(const Build &build);
// "Version 1.0.0" for a public release, "Build #12" for any other build.
std::string buildTitle(const Build &build);

using RuntimeStatus=native::runtime_updates::Status;
struct RuntimeCheck {
    RuntimeStatus status = RuntimeStatus::NotInstalled;
    UpdateOffer offer;
};
RuntimeStatus compareRuntime(const fs::path &root, const native::update::Contract &contract, bool manual);
RuntimeCheck checkRuntime(const Installation &host, bool publicBuild, bool manual, Task &task);
bool runtimeFeedConfigured();

using native::visual_pinball_update::VpxBuild;
inline std::string vpxPage(const VpxBuild &build) {
    if (!build.archive.url.empty()) return "https://github.com/vpinball/vpinball/releases";
    const std::string root = strings::vpxActionsUrl;
    return build.run ? root+"runs/"+std::to_string(build.run) : root+strings::vpxWorkflow;
}
bool checkVpx(VpxBuild &build, const Installation &host, Task &task);
bool stageLatestVpx(const fs::path &work, const fs::path &destination, std::wstring &expected,
                    Task &task, std::wstring &error);
bool updateVpx(VpxBuild &build, Installation &host, Task &task, std::wstring &error);

struct Download {
    Staging work;
    fs::path application, package;
    std::string sha;
    bool current = false;
    fs::path supportRoot, supportHost;
    std::string supportReceipt;
};

bool check(Build &build, Task &task, std::wstring &error, bool useFeed=true);
bool download(const Build &build, Download &files, Task &task, std::wstring &error);
bool prepareSupport(const Build &build, const Installation &host, Download &files,
                    Task &task, std::wstring &error);
bool applyWithSupport(const Download &files, const Installation &host,
                      const std::function<bool(std::wstring &)> &restartApp, std::wstring &error);
UpdateOffer packageOffer(const Build &build, const Download &files);
bool restart(const Download &files, std::wstring &error);
void finishRestart(const std::wstring &previousHash);
} // namespace kiki::lite::actions
