#include "KikiGadgetOperations.h"
#include "app/GadgetVersionText.h"
#include "modules/runtime/packages/SystemDefinitionLoader.h"
#include "UpdateChecklist.h"
#include "modules/updates/sources/PipelineBuild.h"
#include "modules/updates/sources/RuntimeUpdates.h"
#include "core/ProductEdition.h"
#include "modules/game_library/paths/NearbyFolder.h"
#include "modules/game_import/extraction/RomSetStage.h"
#include "platform/windows/DesktopFileOpen.h"
#include "modules/updates/availability/UpdateBatch.h"
#include "GameUpdates.h"
#include "modules/download_accounts/GoogleDriveFiles.h"
#include "modules/runtime/packages/NativeBackendUpdate.h"
#include "modules/runtime/packages/SystemDefinitions.h"
#include "modules/runtime/packages/SystemPackages.h"
#include "modules/updates/policy/ReleaseVersionStore.h"
#include "modules/updates/policy/ReleaseVersionGuard.h"
#include <set>
#include <map>
#include <fstream>
#include <sstream>

namespace kiki::gadget_app {
namespace checklist {
namespace systems=native::systems;
namespace host=native::visual_pinball_update;
namespace support=native::vpx_package_source;
namespace avail=native::update_availability;
using native::wide;
using Progress=update_preview::Progress;

Source softwareSource(AppState *state) {
    return {state->paths.dataRoot, findVpxExecutable(state),
        state->paths.configFile,state->workbench.updateFeed,{}};
}
static Source manualSource(AppState *state) {
    auto input = softwareSource(state);
    std::set<std::wstring> roots;
    for(const auto &table:state->tables) {
        const auto root=selectedRomRoot(state,table);
        if(!root.empty() && roots.insert(root).second) input.roots.push_back(root);
        for(const auto &installed:table.extractedRomRoots)
            if(!installed.empty() && roots.insert(installed).second)input.roots.push_back(installed);
    }
    return input;
}
static std::wstring revision(const std::string &id) {return wide(id.substr(0,7));}
struct UpdateWorkFolder : native::rom_set_install::stage::VerificationDirectory {
    ~UpdateWorkFolder() {
        if(!path.empty()) { std::error_code ec; fs::remove_all(path,ec); }
    }
};

void inspect(const Source &input,Catalog &catalog,const AvailableUpdates &offers,const std::atomic<bool> &cancel,
             const Progress &progress) {
    auto &model=catalog.model;
    auto &items=model.items;
    const auto &contract=catalog.contract;
    const auto offered=[&](avail::Kind kind) {
        return std::any_of(offers.offers.begin(),offers.offers.end(),[&](const auto &o){return o.kind==kind;});
    };
    const auto local=wide(KIKI_GADGET_VERSION);
    const auto latest=wide(contract.releaseVersion);
    const auto high=native::update_policy::loadHighestAcceptedReleaseVersion(input.config);
    // An edition with its own update source never reads the public ones.
    const bool own=edition_update::available();
    if(own) {
        const auto &offer=catalog.edition;
        auto &app=items[Gadget];
        if(offer.newer())
            app.offer(wide(native::pipeline::installedVersion()),offer.label.empty()?wide(offer.version):offer.label,
                      wide(offer.sha256)+offer.label,offer.bytes);
        else {
            app.status=offer.status;
            model.partial=model.partial || !offer.checked;
        }
        model.bundleWithGadget(edition_update::additionalRuntimes());
    }
    if(!own && offered(avail::Kind::Gadget) && !avail::newerGadget(high,latest))
        for(const auto &component:contract.components) if(component.id=="kiki-gadget")
            items[Gadget].offer(L"v"+local,L"v"+latest,wide(component.file.sha256),component.file.size);
    const auto *package=support::selectedPackage(contract,support::Channel::Stable);
    if(own) {}
    else if(input.vpx.empty())items[Plugin].status=items[Stern].status=L"Setup required";
    else if(catalog.acceptedFeed.empty()) {
        items[Plugin].status=items[Stern].status=L"Check failed";
        model.partial=true;
    }
    else if(!package||contract.vpxPackageFiles.empty())items[Plugin].status=items[Stern].status=L"Not listed";
    else if(catalog.installed.empty())items[Plugin].status=items[Stern].status=L"Use setup or repair";
    else if(offered(avail::Kind::Plugin)) {
        auto &installed=catalog.installed;
        if(!native::vpxsetup::inspect(input.vpx).ready())
            items[Plugin].status=items[Stern].status=L"Use setup or repair";
        else if(avail::newerGadget(wide(contract.minimumGadgetVersion),local))
            items[Plugin].status=items[Stern].status=L"Update Gadget first";
        else {
            const auto key=wide(package->sha256);
            const auto &plugin=installed[kiki::product::edition.plugin];
            items[Plugin].offer(plugin.empty()?L"Installed":revision(plugin),revision(package->sha256),key,package->size);
            for(const auto &file:contract.vpxPackageFiles) {
                if(file.name==kiki::product::edition.plugin && installed[file.name]!=file.sha256)
                    items[Plugin].offered=revision(file.sha256);
                if(file.name==kiki::product::runtime
                        && installed[file.name]!=file.sha256)
                    items[Stern].offer(installed[file.name].empty()?L"Installed":revision(installed[file.name]),
                                       revision(file.sha256),key,0);
            }
        }
    }
    if(cancel)return;
    if(own) {}
    else if(native::pipeline::usePipelineUpdates(input.feed)) {
        const auto &build=catalog.gadgetBuild;
        // A public release is named by its version, any other build by its number.
        const bool release=!build.version.empty();
        const auto current=release?wide(native::pipeline::installedVersion())
                                  :L"#"+std::to_wstring(native::pipeline::installedRun());
        auto &app=items[Gadget];
        if(!build.id) {
            app.status=L"Check failed";
            model.partial=true;
        } else if(native::pipeline::standing(build)==native::pipeline::Standing::Newer) {
            app.offer(current,wide(native::pipeline::buildLabel(build)),
                      wide(build.app.sha),build.app.bytes);
        } else app.status=(release?L"Version "+current
                                  :L"Build "+std::to_wstring(native::pipeline::installedRun()))+L" (current)";
    } else if(native::runtime_updates::hasPrivateFeed() &&
              (input.feed.empty() || native::runtime_updates::isPublicFeed(input.feed))) {
        items[Gadget].status=L"Local build";
    } else if(catalog.acceptedFeed.empty()) {
        model.partial=true;
        items[Gadget].status=L"Check failed";
        for(const auto &[row,entry]:catalog.runtimes)
            items[row].status=L"Check failed";
    }
    if(cancel)return;
    if(progress)progress({L"Checking Visual Pinball builds",{}});
    auto &vpx=items[Vpx];
    auto version=host::installedVersion(input.vpx);
    if(input.vpx.empty()||!host::isSupportedVersion(version))vpx.status=L"Use Guided Setup";
    else {
        auto &build=catalog.vpx;
        UpdateWorkFolder work;
        std::error_code ec;
        const auto temp=fs::temp_directory_path(ec);
        if(!catalog.manual || ec || !work.reserve(temp,nullptr,L".vpx-check") ||
           !host::latestBuild(version,work.path,cancel,build)) {
            if(cancel)return;
            build={};
            build.candidate=host::publicHost();
            build.comparison=host::compareVersion(version,build.candidate);
        }
        const auto &candidate=build.candidate;
        if(build.comparison==host::RevisionComparison::Older) {
            vpx.offer(std::to_wstring(version[3]),std::to_wstring(candidate.version[3]),
                      build.run ? wide(build.archive.sha) : candidate.fileId,
                      build.run ? build.archive.bytes : host::kHostBytes);
        } else if(build.comparison==host::RevisionComparison::Unknown){vpx.status=L"Unknown version";model.partial=true;}
        else if(catalog.manual && !build.run) vpx.status=L"Pinned build current";
    }
}

struct BuildDownload : UpdateWorkFolder {
    bool fetch(const native::pipeline::Artifact &app,const fs::path &archive,
               const std::atomic<bool> &cancel,const Progress &progress) const {
        const auto file=archive.filename().wstring();
        progress({L"Downloading Gadget",file,0,app.bytes});
        return native::pipeline::download(native::pipeline::repo,app,archive,cancel,[&](uint64_t n){
            progress({L"Downloading Gadget",file,n,app.bytes});
        },[&]{progress({L"Verifying Gadget",file});}) && !cancel;
    }
};

struct Batch {
    VpxSetupContext context;
    Catalog catalog;
    Source input;
    VpxSetupResult result;
    BatchReport report;
    native::pipeline::GadgetUpdate gadget;
    bool gadgetReady=false;
    // The result of the edition's own update, and Gadget's busy flag that keeps
    // its own game launches blocked while it runs.
    edition_update::Applied edition;
    std::atomic<bool> *launchesBlocked=nullptr;

    bool apply(const Model &selection,const std::atomic<bool> &cancel,const Progress &progress) {
        const auto &data=input.data;
        const auto &dir=context.paths.updateDirectory;
        auto attempt=[&](int row,std::wstring name,auto work) {
            return report.attempt(row,std::move(name),cancel,[&](std::wstring &error) {
                progress({std::wstring(L"Updating ")+selection.items[row].name,{}});
                return work(error);
            },[](const char *why){return wide(why);});
        };
        const auto log=[&](const std::wstring &s){if(context.log)context.log->write(L"[updates] "+s);};
        if(selection.selected(Vpx))attempt(Vpx,selection.items[Vpx].name,[&](auto &error) {
            std::wstring folder,archive,installed;
            if(!host::existingInstallationRoot(input.vpx,&folder,&error))return false;
            const auto &build=catalog.vpx;
            const auto &candidate=build.candidate;
            const host::OnProgress reportHost=[&](const host::Progress &p){
                using Stage=host::Progress::Stage;
                const auto phase=p.stage==Stage::Download?L"Downloading Visual Pinball":
                    p.stage==Stage::Verify?L"Verifying Visual Pinball":
                    p.stage==Stage::Unpack?L"Unpacking Visual Pinball":L"Installing Visual Pinball";
                progress({phase,p.filename.empty()?candidate.fileName:p.filename,
                          p.bytes,p.totalBytes,p.files,p.totalFiles});
            };
            const auto eligible=[&] {
                const auto version=host::installedVersion(input.vpx);
                if(host::isSupportedVersion(version) &&
                   host::compareVersion(version,candidate)==host::RevisionComparison::Older)return true;
                error=L"The selected installation has changed. Check for updates again.";
                return false;
            };
            if(!eligible())return false;
            UpdateWorkFolder work;
            if(build.run) {
                if(!work.reserve(dir,&error,L".vpx-download"))return false;
                archive=(work.path/L"vpx.zip").wstring();
                progress({L"Downloading Visual Pinball",candidate.fileName,0,build.archive.bytes});
                if(!native::pipeline::download(host::repository,build.archive,archive,cancel,[&](uint64_t n){
                    progress({L"Downloading Visual Pinball",candidate.fileName,n,build.archive.bytes});
                },[&]{progress({L"Verifying Visual Pinball",candidate.fileName});})) {
                    error=L"Could not download and verify the selected Visual Pinball build.";
                    return false;
                }
                std::vector<native::zip::ArchiveMember> members;
                if(!native::zip::inspectArchive(archive,&members,&error) || !host::validateArchive(members,&error))return false;
            } else if(!host::obtainArchive(candidate,dir,log,&cancel,&archive,&error,reportHost))return false;
            if(cancel || !eligible() ||
               !host::installOverExisting(archive,candidate,folder,dir,log,&cancel,&installed,&error,reportHost))
                return false;
            result.installedVpxExecutable=installed;
            result.ok=true;
            std::error_code ignored;
            fs::remove(archive,ignored);
            return true;
        });
        if(edition_update::available()) {
            // Gadget, its plugin and runtime come together from the edition's own source.
            if(!selection.selected(Gadget) || !catalog.edition.newer() || cancel) return !cancel;
            const auto target=result.installedVpxExecutable.empty()?input.vpx:result.installedVpxExecutable;
            struct Blocked {
                std::atomic<bool> *flag; bool previous;
                ~Blocked(){ if(flag) flag->store(previous); }
            } blocked{launchesBlocked,launchesBlocked && launchesBlocked->exchange(true)};
            edition=edition_update::apply({data,context.paths.executable,target,{},
                                           [&](const std::wstring &text){log(text);}},catalog.edition,
                                          gadget,updateId(),cancel,progress);
            gadgetReady=edition.restart;
            if(!edition.ok) report.problem(Gadget,L"Kiki Gadget",edition.message);
            else if(!edition.message.empty())
                report.entries.push_back({Group,L"Kiki Gadget",BatchReport::Status::Skipped,edition.message});
            else report.entries.push_back({Gadget,L"Kiki Gadget",BatchReport::Status::Updated,{}});
            return !cancel;
        }
        // A combined update must wait for the restart decision. Publishing
        // here would check the new runtime against the old running host.
        if(selection.selected(Plugin) && !selection.selected(Gadget)) {
            std::wstring label=selection.items[Plugin].name;
            if(selection.selected(Stern))label+=L" + " + selection.items[Stern].name;
            attempt(Plugin,label,[&](auto &error) {
                const auto &target=result.installedVpxExecutable.empty()?input.vpx:result.installedVpxExecutable;
                std::wstring folder;
                if(!host::existingInstallationRoot(target,&folder,&error))return false;
                support::StagedPackage staged;
                struct Cleanup {
                    support::StagedPackage &package;
                    ~Cleanup(){support::discard(&package);}
                } cleanup{staged};
                const auto channel=support::Channel::Stable;
                auto selected=support::selectedPackage(catalog.contract,channel);
                if(!selected){error=L"The signed feed has no matched plugin package.";return false;}
                auto package=*selected;
                package.minimumGadgetVersion=wide(catalog.contract.minimumGadgetVersion);
                std::wstring requiredVersion;
                if(!support::stageNewestWindowsPackage(dir,log,&staged,&error,channel,&package,
                        wide(KIKI_GADGET_VERSION),&requiredVersion,{},progress))return false;
                if(cancel){error=L"Update cancelled.";return false;}
                if(!native::vpxsetup::installedPackageMatches(staged.extractedRoot,target)) {
                    progress({L"Installing plugin and runtime",staged.selected.fileName});
                    setAsidePreviousRuntime(context);
                    if(!native::vpxsetup::publishInitialInstall(staged.extractedRoot,target,backupTimestamp(),false,
                        &error,&result.changedFiles,&result.deferredCleanup))return false;
                }
                result.installedPackageSha256=selection.items[Plugin].revision;
                result.ok=true;
                return true;
            });
        }
        if(selection.selected(Gadget) && catalog.gadgetBuild.id && !cancel) {
            // Keep the exact build shown to the user, even if a newer run finishes.
            const auto &app=catalog.gadgetBuild.app;
            BuildDownload work;
            std::wstring error;
            if(!work.reserve(dir,&error,L".gadget-download")) {
                report.problem(Gadget,L"Kiki Gadget",L"Could not create a temporary download folder.");
                return !cancel;
            }
            const bool release=!catalog.gadgetBuild.version.empty();
            const auto file=work.path/(release ? L"kiki-gadget.exe" : L"gadget.zip");
            if(!work.fetch(app,file,cancel,progress)) {
                report.problem(Gadget,L"Kiki Gadget",L"Could not download and verify the selected build.");
            } else if(!cancel) {
                progress({L"Preparing Gadget for restart",kiki::product::edition.wideApplication});
                gadgetReady=release
                    ? gadget.stageExecutable(file,app.sha,context.paths.executable,data,updateId(),error)
                    : gadget.stage(file,app,context.paths.executable,data,updateId(),error);
                if(gadgetReady) {
                    const auto &target=result.installedVpxExecutable.empty()?input.vpx:result.installedVpxExecutable;
                    gadgetReady=gadget.prepareSupport(target,catalog.envelope,selection.selected(Plugin),progress,error);
                }
                if(!gadgetReady)report.problem(Gadget,L"Kiki Gadget",error);
            }
        }
        return !cancel;
    }
};
} // namespace checklist

namespace {
// Save a portable copy without replacing a customized installation.
struct PreviewDownload {
    std::wstring error=L"Could not check for Gadget builds. Try again or open the builds page.";
    fs::path saved;
    void run(const std::atomic<bool> &cancel, const update_preview::Progress &progress) {
        namespace source=native::pipeline;
        const fs::path folder=native::nearby::shellDownloadsFolder();
        checklist::BuildDownload work;
        if(!folder.is_absolute() || !work.reserve(folder,nullptr,L".gadget-download")){
            error=L"Check that your Downloads folder is writable.";
            return;
        }
        source::Build build;
        if(!source::latest(source::Edition::Gadget,build,work.path,cancel)){
            if(build.noRuns)error=L"No successful Gadget builds are available yet.";
            return;
        }
        const auto name=!build.version.empty()
            ? native::wide(source::publicAssetName(source::Edition::Gadget))
            : L"Kiki-Gadget-Windows-x64-"+std::to_wstring(build.number)+L"-"+
              native::wide((build.revision.empty() ? build.app.sha : build.revision).substr(0,8))+L".zip";
        const auto target=folder/name;
        if(source::hash(target)==build.app.sha){ saved=target; return; }
        const auto file=work.path/name;
        error=L"The Gadget build could not be downloaded or verified. No files were replaced.";
        if(!work.fetch(build.app,file,cancel,progress))return;
        if(cancel)return;
        if(build.version.empty()){
            if(!source::validGadgetArchive(file))return;
        }else{
            DWORD type{};
            if(!GetBinaryTypeW(file.c_str(),&type) || type!=SCS_64BIT_BINARY)return;
        }
        progress({L"Saving Gadget to Downloads",name});
        source::saveBuildCopy(file,target,build.app.sha,saved,error);
    }
};

// The edition's own update prepares its restart before it changes anything
// outside the executable. A declined restart leaves it prepared; Gadget then
// starts no game until the restart, and says why.
bool finishEditionUpdate(AppState *state,checklist::Batch &batch,const std::wstring &summary,bool warning) {
    const auto &edition=batch.edition;
    if(!edition.restart)return false;
    state->preparedUpdateHelper=edition.helper;
    state->preparedUpdateJournal=edition.journal;
    const auto version=native::wide(batch.catalog.edition.version);
    auto message=summary.empty()?std::wstring{}:summary+L"\r\n\r\n";
    message+=L"Gadget "+version+L" is ready";
    if(edition.replaced) message+=L", with its VPX plugin and runtime already installed";
    message+=L". Restart now to finish the update? Your settings and library will stay in place.";
    const bool accepted=native::notice::show(state->window,message.c_str(),L"Restart Gadget?",
        MB_YESNO|(warning?MB_ICONWARNING:MB_ICONINFORMATION))==IDYES;
    if(accepted && !gameUpdateBusy(state)) {
        startPreparedUpdate(state);
        return true;
    }
    const std::wstring later=L"The update to Gadget "+version+L" is prepared. Restart to finish it: choose "
        L"Check for Updates, then Update Now. Until then Gadget starts no games.";
    setUpdateUi(state,UpdateUiState::Available,later);
    native::notice::show(state->window,later.c_str(),L"Restart to finish the update",MB_OK|MB_ICONINFORMATION);
    return true;
}
}

void showUpdateChecklist(AppState *state) {
    if (state && state->closeDeadline) return;  // closing: open nothing new
    using namespace checklist;
    if(state->checklistOpen)return;
    auto busy=[&](HWND owner){
        if(!gameUpdateBusy(state))return false;
        native::notice::show(owner,L"Finish the current game, installation or download before updating.",
            L"Gadget is busy",MB_OK|MB_ICONINFORMATION);
        return true;
    };
    if(busy(state->window))return;
    state->checklistOpen=true;
    if(state->sharedAccessCheck.busy() || state->availableUpdateCheck.busy())state->nextAvailableUpdateCheck=0;
    state->sharedAccessCheck.cancel();
    state->availableUpdateCheck.cancel();
    Batch batch;
    batch.launchesBlocked=&state->vpxSetupRunning;
    batch.input=manualSource(state);
    batch.context={state->paths,batch.input.vpx,&state->log,state->window,state->probe.path};
    PreviewDownload preview;
    update_preview::Actions actions;
    actions.preview=[&](const auto &cancel,const auto &progress){preview.run(cancel,progress);};
    actions.check=[&](const auto &cancel,const auto &progress){return discover(batch.input,batch.catalog,cancel,progress);};
    actions.confirm=[&](HWND owner,const Model &){
        if(busy(owner))return false;
        if(batch.input.vpx!=findVpxExecutable(state)||batch.input.feed!=state->workbench.updateFeed) {
            native::notice::show(owner,L"Your setup changed. Reopen Check for Updates.",L"Setup changed",MB_OK|MB_ICONWARNING);
            return false;
        }
        // The selected rows are the user's request to install the published files.
        return true;
    };
    actions.apply=[&](const Model &selection,const auto &cancel,const auto &progress) {
        return batch.apply(selection,cancel,progress);
    };
    Model selection;
    const auto outcome=update_preview::show(state->window,state->workbench.launchpadPalette,
        state->paths.configDirectory,actions,selection);
    state->checklistOpen=false;
    native::systems::loadDefinitions(findVpxExecutable(state),true);
    if (!selection.checking) {
        setSharedAccess(state, batch.catalog.sharedAccess);
    }
    if(outcome==update_preview::Result::Applied)
        for(int row : selection.order)
            if(selection.selected(row)&&batch.report.completed(row==Stern?Plugin:row))
                selection.items[row].muted=true;
    if(!selection.checking)state->checklistAlert=selection.alert();
    else state->nextAvailableUpdateCheck=0;
    invalidateAvailableUpdateBadges(state);
    if(outcome==update_preview::Result::PreviewDownload){
        if(preview.saved.empty()){
            const bool release=native::pipeline::configured();
            const auto question=release ? L"\r\n\r\nOpen Kiki releases?" : L"\r\n\r\nOpen GitHub Actions?";
            if(native::notice::show(state->window,(preview.error+question).c_str(),
                L"Gadget build unavailable",MB_YESNO|MB_ICONWARNING)==IDYES)
                native::desktop_file::openUrl(release ? L"https://github.com/Kiki-pinball/kiki/releases"
                    : L"https://github.com/Kiki-pinball/kiki-gadget/actions/workflows/build.yml");
        }else{
            auto message=L"Verified in Downloads\r\n"+preview.saved.filename().wstring()+
                (preview.saved.extension()==L".exe" ? L"\r\n\r\nRun the EXE directly to try it."
                                                   : L"\r\n\r\nExtract this ZIP to a separate folder to try it.")+
                L" Your installed Gadget, plugin and runtime are unchanged.";
            if(native::notice::show(state->window,(message+L"\r\n\r\nOpen Downloads?").c_str(),
                L"Gadget build ready",MB_YESNO|MB_ICONINFORMATION)==IDYES)
                ShellExecuteW(state->window,L"open",preview.saved.parent_path().c_str(),nullptr,nullptr,SW_SHOWNORMAL);
        }
        return;
    }
    if(outcome==update_preview::Result::Options){if(!busy(state->window))showUpdateTools(state);return;}
    if(outcome==update_preview::Result::Close)return;
    state->nextAvailableUpdateCheck=0;
    forgetInspectedRoots(state);
    refreshSimpleSelection(state);
    auto &report=batch.report;
    if(outcome==update_preview::Result::Failed)
        report.problem(Group,L"Update process",L"The operation stopped before every item could be checked.");
    if(batch.result.ok) {
        std::wstring issue;
        const bool cleanup=!batch.result.deferredCleanup.empty();
        batch.result.probeAfterRestart=batch.edition.runtimeAwaitingRestart();
        finishVpxSetup(state,std::make_unique<VpxSetupResult>(std::move(batch.result)),&issue);
        if(!issue.empty())report.problem(Group,L"Visual Pinball setup",issue);
        if(cleanup)report.entries.push_back({Group,L"Temporary files",BatchReport::Status::Skipped,
            L"Gadget will retry temporary file cleanup at startup or during the next installation."});
    }
    const auto summary=report.summary();
    if(!summary.empty())state->log.write(L"[updates] "+summary);
    if(edition_update::available() && selection.selected(Gadget) && outcome==update_preview::Result::Applied) {
        if(finishEditionUpdate(state,batch,summary,report.issues())) return;
    } else if(selection.selected(Gadget)&&outcome==update_preview::Result::Applied) {
        if(!batch.catalog.gadgetBuild.id) {
            startChecklistGadgetUpdate(state,batch.catalog.acceptedFeed,summary,report.issues(),selection.selected(Plugin));
            return;
        }
        if(batch.gadgetReady) {
            auto message=summary.empty()?std::wstring{}:summary+L"\r\n\r\n";
            const auto &ready=batch.catalog.gadgetBuild;
            message+=ready.version.empty()?L"Gadget build "+std::to_wstring(ready.number)
                                         :L"Gadget "+wide(ready.version);
            message+=batch.gadget.paired()
                ? L" and its matching VPX plugin and runtime are ready. Close Visual Pinball before continuing. Install them together and restart Gadget now?"
                : L" is ready. Replace this copy of Gadget and restart now?";
            message+=L" Your settings and library will stay in place.";
            if(native::notice::show(state->window,message.c_str(),L"Restart Gadget?",
                    MB_YESNO|(report.issues()?MB_ICONWARNING:MB_ICONINFORMATION))!=IDYES || busy(state->window))
                return;
            std::wstring error;
            if(!batch.gadget.commit(state->preparedUpdateHelper,state->preparedUpdateJournal,error)){
                native::notice::show(state->window,error.c_str(),L"Could not prepare Gadget update",MB_OK|MB_ICONERROR);
                return;
            }
            startPreparedUpdate(state);
            return;
        }
    }
    native::notice::show(state->window,summary.c_str(),report.issues()?L"Update results":L"Updates complete",
        MB_OK|(report.issues()?MB_ICONWARNING:MB_ICONINFORMATION));
}
} // namespace kiki::gadget_app
