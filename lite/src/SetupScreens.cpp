#include "Wizard.h"
#include "Strings.h"
#include "Widgets.h"
#include "modules/vpx/setup/VpxRelease.h"
#include "platform/ImportFile.h"
#ifdef _WIN32
#include "core/ProductEdition.h"
#endif

#include <FL/filename.H>

namespace kiki::lite::ui {
using namespace native;
namespace vpx = visual_pinball_update;

void Wizard::openGuide() {
    fl_open_uri(strings::createTableUrl);
}

void Wizard::chooseHost() {
#ifdef _WIN32
    const auto file = setupPicker_(*this,{strings::chooseExe,false,strings::vpxName,"*.exe"});
#elif defined(__APPLE__)
    const auto file = setupPicker_(*this,{strings::chooseMacApp,true});
#else
    const auto file = setupPicker_(*this,{strings::chooseLinuxApp,false});
#endif
    if (file.empty()) return;
    std::wstring problem;
    if (!inspectHost(file,pendingHost_,problem)) { fail(problem); return; }
    if (pendingHost_.executable == host_.executable) pendingHost_.tables = host_.tables;
    go(Page::Folders);
}

void Wizard::chooseParent() {
    const auto folder = setupPicker_(*this,{strings::chooseParent,true});
    if (folder.empty()) return;
    parent_ = folder;
    go(Page::Install);
}

void Wizard::welcome() {
    setupTitle(Symbol::Host,strings::guidedSetup,strings::setupIntro);
    const auto &current = pendingHost_.executable.empty() ? host_ : pendingHost_;
    const bool found = !current.executable.empty();
    int y = body;
    if (found) {
        card(left,y,content,Symbol::Check,strings::useCurrent,showPath(current.executable),[this] {
            if (pendingHost_.executable.empty()) pendingHost_ = host_;
            go(Page::Folders);
        },Style::FirstRoute);
        y += 94;
    }
    card(left,y,content,Symbol::Download,strings::newInstall,
#ifdef _WIN32
         strings::latestVpx,
#else
         strings::downloadVpxPrefix + utf8(vpx::kRelease) + ".",
#endif
         [this] { chooseParent(); },found ? Style::Route : Style::FirstRoute);
    card(left,y+94,content,Symbol::Host,found ? strings::chooseAnother : strings::useExisting,
         utf8(hostSelectionHint()),[this] { chooseHost(); });
    if (!host_.executable.empty()) back(Page::Home);
#if defined(KIKI_LITE_MEMBER_UPDATES) && !defined(_WIN32)
    else button(left,footer,187,strings::actionsTitle,[this]{checkMembers();},Style::Plain,Symbol::Download);
#elif defined(KIKI_LINUX_UPDATES)
    else button(left,footer,187,strings::actionsTitle,[this]{checkLinux();},Style::Plain,Symbol::Download);
#endif
#ifdef _WIN32
    else {
        actionsButton();
        button(224,footer,127,strings::shortcuts,[this]{go(Page::Shortcuts);},Style::Quiet);
    }
#endif
}

void Wizard::install() {
    setupTitle(Symbol::Download,strings::guidedSetup,strings::installIntro);
    panel(left,body,content,72);
    item(left,body+1,content-110,Symbol::Folder,strings::installFolder,
         showPath(parent_ / io::path(hostFolderName())));
    button(right-106,body+17,91,strings::change,[this] { chooseParent(); });
#ifdef _WIN32
    notice(body+90,strings::latestHint,Symbol::Shield);
#else
    notice(body+90,strings::installHint,Symbol::Shield);
#endif
    back(Page::Welcome);
    button(right-210,footer,210,strings::downloadAndInstall,[this] {
        start(strings::installingVpx,Page::Folders,[this](Task &task, std::wstring &why) {
            return installHost(parent_,pendingHost_,task,why);
        });
    },Style::Primary,Symbol::Download);
}

void Wizard::folders() {
    setupTitle(Symbol::Folder,strings::guidedSetup,strings::foldersIntro);
    panel(left,body,content,143);
    item(left,body+1,content,Symbol::Host,strings::versionPrefix + utf8(pendingHost_.version),
         showPath(pendingHost_.executable));
    rule(left+1,body+71,content-2);
    item(left,body+72,content-115,Symbol::Folder,strings::tablesFolder,showPath(pendingHost_.tables));
    button(right-108,body+88,92,strings::change,[this] {
        const auto folder = setupPicker_(*this,{strings::chooseTables,true});
        if (folder.empty()) return;
        pendingHost_.tables = folder;
        go(Page::Folders);
    });
    notice(312,strings::foldersHint,Symbol::Info);
    back(Page::Welcome);
    button(right-183,footer,183,strings::useFolders,[this] {
        Installation checked;
        std::wstring problem;
        if (!inspectHost(pendingHost_.executable,checked,problem)) { fail(problem); return; }
        checked.tables = pendingHost_.tables;
        host_ = std::move(checked);
        pendingHost_ = {};
#ifdef KIKI_LINUX_UPDATES
        stopLinux();
        linuxSupportPending_=false;
        scheduleLinux(4);
#endif
        save();
        go(Page::Home);
    },Style::Primary,Symbol::Next);
}

void Wizard::home() {
    const bool ready = saved_ && host_.hasKiki;
    setupTitle(ready ? Symbol::Check : saved_ ? Symbol::Install : Symbol::Error,
               ready ? strings::homeTitle : strings::guidedSetup,
               ready ? strings::homeIntro : saved_ ? strings::supportIntro : strings::saveIntro);
    panel(left,body,content,214);
    item(left,body+1,content-186,Symbol::Host,strings::versionPrefix + utf8(host_.version),showPath(host_.executable));
    button(right-178,body+17,162,strings::guidedSetup,[this] {
        pendingHost_ = host_;
        go(Page::Welcome);
    });
    rule(left+1,body+71,content-2);
    item(left,body+72,content-115,Symbol::Folder,strings::tablesFolder,showPath(host_.tables));
    button(right-108,body+88,92,strings::change,[this] {
        pendingHost_ = host_;
        go(Page::Folders);
    });
    rule(left+1,body+142,content-2);
    const auto target = host_.plugins / "kiki";
    std::error_code ec;
    bool repair = false;
#ifdef _WIN32
    repair = !host_.hasKiki && product::edition.publicUpdates && fs::is_directory(target,ec);
#endif
    if (host_.hasKiki || repair) {
        const auto label = updated_ ? (changed_ ? strings::updated : strings::unchanged) : strings::supportReady;
        if (repair) item(left,body+143,content-152,Symbol::Error,strings::checkKiki,showPath(target),amber);
        else item(left,body+143,content-152,Symbol::Check,label,showPath(target),lime);
        button(right-144,body+159,128,repair ? "Repair Kiki" : strings::updateKiki,[this] {
            offer_ = {};
#ifdef KIKI_LINUX_UPDATES
            if (hasBundle()) { checkLinux(); return; }
#endif
#ifdef KIKI_KIT_UPDATES
            choosePlugin(); // Keep the local folder picker available offline.
#else
            if (onlineUpdatesAvailable()) go(Page::Update);
            else choosePlugin();
#endif
        });
        updated_ = false;
    } else if (fs::exists(target,ec) || ec) {
        item(left,body+143,content-152,Symbol::Error,strings::checkKiki,showPath(target),amber);
        button(right-144,body+159,128,strings::checkAgain,[this] { checkPlugin(); },Style::Plain,Symbol::Retry);
    } else if (hasBundle()) {
        item(left,body+143,content-152,Symbol::Install,strings::bundledTitle,strings::bundledHint,amber);
        button(right-144,body+159,128,strings::installKiki,[this] {
            start(strings::installingKiki,Page::Home,[this](Task &task, std::wstring &why) {
                return installBundledSupport(host_,task,why);
            });
        });
#ifdef _WIN32
    } else if (actions::runtimeFeedConfigured()) {
        item(left,body+143,content-354,Symbol::Install,strings::supportTitle,strings::supportHint,amber);
        button(right-350,body+159,182,strings::chooseZip,[this] { choosePlugin(); });
        button(right-158,body+159,142,strings::installKiki,[this] {
            start(strings::installingKiki,Page::Home,[this](Task &task, std::wstring &why) {
                return installOnlineSupport(host_,task,why);
            });
        },Style::Primary,Symbol::Download);
#endif
    } else {
#ifdef _WIN32
        const auto action = strings::chooseZip;
        const auto detail = strings::extractPlugin;
#else
        const auto action = strings::chooseFolderKiki;
#ifdef KIKI_LINUX_UPDATES
        const auto detail = strings::linuxLocal;
#else
        const auto detail = strings::copyPlugin;
#endif
#endif
        item(left,body+143,content-211,Symbol::Install,strings::installKiki,detail,amber);
        button(right-198,body+159,182,action,[this] { choosePlugin(); });
    }
    if (!saved_)
        notice(379,strings::settingsWarning,
               Symbol::Error,amber);
    else
        notice(379,ready ? strings::readyHint : strings::pluginRequirement);
#ifdef _WIN32
    actionsButton();
    button(224,footer,127,strings::shortcuts,[this]{go(Page::Shortcuts);},Style::Quiet);
#elif defined(KIKI_LITE_MEMBER_UPDATES)
    button(left,footer,187,strings::actionsTitle,[this]{checkMembers();},Style::Plain,Symbol::Download);
#elif defined(KIKI_KIT_UPDATES)
    if (host_.hasKiki) button(left,footer,187,"Check for updates",[this] {
        offer_ = {};
        start(strings::checkingUpdates,Page::Update,[this](Task &task,std::wstring &why) {
            return checkForUpdates(offer_,task,why);
        });
    },Style::Plain,Symbol::Download);
#elif defined(KIKI_LINUX_UPDATES)
    button(left,footer,187,strings::actionsTitle,[this]{checkLinux();},Style::Plain,Symbol::Download);
#endif
    if (!saved_)
        button(right-151,footer,151,strings::retrySave,[this] { save(); go(Page::Home); },Style::Primary,Symbol::Retry);
    else if (ready)
        button(right-151,footer,151,strings::addGame,[this] { go(Page::Sources); },Style::AddGame,Symbol::Plus);
}

void Wizard::choosePlugin() {
#ifdef _WIN32
    const auto file = setupPicker_(*this,{strings::chooseZip,false,strings::pluginFilter,"*.zip"});
#else
    const auto file = setupPicker_(*this,{strings::chooseExtracted,true});
#endif
    if (file.empty()) return;
#ifdef _WIN32
    std::error_code ec;
#endif
    if (host_.hasKiki
#ifdef _WIN32
        || (product::edition.publicUpdates && fs::is_directory(host_.plugins/"kiki",ec))
#endif
        ) {
        offer_ = localUpdate(file);
        go(Page::Update);
        return;
    }
    start(strings::installingKiki,Page::Home,[this,file](Task &task, std::wstring &why) {
        return installSupport(file,host_,task,why);
    });
}

void Wizard::update() {
#ifdef KIKI_KIT_UPDATES
    if (!offer_.kitVersion.empty()) {
        title("Gadget Lite updates", offer_.label);
        back(Page::Home);
        if (!offer_.stage) return;
        panel(left,body,content,72);
        item(left,body+1,content,Symbol::Folder,strings::updateTarget,showPath(host_.plugins / "kiki"));
        notice(313,strings::updateHint,Symbol::Shield);
        button(right-202,footer,202,"Update and restart",[this] {
            start("Updating Gadget Lite",Page::Home,[this](Task &task,std::wstring &why) {
                return updateSupport(offer_,host_,changed_,task,why);
            });
        },Style::Primary,Symbol::Install);
        return;
    }
#endif
    const auto action = host_.hasKiki ? strings::updateKiki : "Repair Kiki";
    title(action,strings::updateIntro);
    panel(left,body,content,143);
    item(left,body+1,content,Symbol::Folder,strings::updateTarget,showPath(host_.plugins / "kiki"));
    rule(left+1,body+71,content-2);
    item(left,body+72,content-116,Symbol::Archive,strings::updateSource,
         offer_.stage ? offer_.label : strings::noFile);
    button(right-108,body+88,92,offer_.stage ? strings::change : strings::browse,[this] { choosePlugin(); });
    notice(313,strings::updateHint,Symbol::Shield);
    back(Page::Home);
    if (offer_.stage) {
        button(right-163,footer,163,action,[this] {
            start(strings::updatingKiki,Page::Home,[this](Task &task, std::wstring &why) {
                updated_ = updateSupport(offer_,host_,changed_,task,why);
                return updated_;
            });
        },Style::Primary,Symbol::Install);
    } else if (onlineUpdatesAvailable()) {
        button(right-163,footer,163,strings::checkOnline,[this] {
            start(strings::checkingUpdates,Page::Update,[this](Task &task, std::wstring &why) {
                return checkForUpdates(offer_,task,why);
            });
        },Style::Primary,Symbol::Download);
    }
}

#ifdef _WIN32
void Wizard::actionsButton() {
#ifdef KIKI_LITE_MEMBER_UPDATES
    button(left,footer,187,strings::actionsTitle,[this]{checkMembers();},Style::Plain,Symbol::Download);
#else
    button(left,footer,187,strings::actionsTitle,[this]{checkUpdates();},Style::Plain,Symbol::Download);
#endif
}

void Wizard::checkUpdates() {
    if (job_ || actionFiles_) return;
    stopMonitor();
    actionBuild_={};
    vpxBuild_={};
    runtimeCheck_={actions::RuntimeStatus::Unavailable,{}};
    packageApplied_=false;
    go(Page::Actions);
    start(strings::actionsCheck,Page::Actions,[this](Task &task,std::wstring &why) {
        actions::check(actionBuild_,task,why);
        if (task.cancelled) return false;
        if (host_.hasKiki) task.report(35,wide(strings::runtimeChecking));
        runtimeCheck_=actions::checkRuntime(host_,!actionBuild_.releasePage.empty(),true,task);
        if (!task.cancelled && !host_.executable.empty()) actions::checkVpx(vpxBuild_,host_,task);
        return !task.cancelled;
    });
    scheduleUpdates(runtime_updates::intervalSeconds);
}

void Wizard::actionsPage() {
    title(strings::actionsTitle,strings::actionsIntro);
    back(host_.executable.empty() ? Page::Welcome : Page::Home);
    button(left+98,footer,119,actionBuild_.releasePage.empty() ? strings::actionsLink : strings::releaseLink,[this] {
        fl_open_uri(actions::page(actionBuild_).c_str());
    },Style::Quiet);
    button(left+221,footer,117,vpxBuild_.archive.url.empty() ? strings::vpxActions : strings::vpxReleases,[this] {
        fl_open_uri(actions::vpxPage(vpxBuild_).c_str());
    },Style::Quiet);
    using actions::Availability;
    const auto status = actions::availability(actionBuild_);
    const auto build = status == Availability::Unavailable ?
        std::string(actionBuild_.noRuns ? strings::actionsNoRuns : strings::actionsMissing) :
        actions::buildTitle(actionBuild_);
    const bool ready = bool(actionFiles_);
    const bool paired = ready && !actionFiles_->supportRoot.empty();
    const bool standalone = actionBuild_.id && !actionBuild_.support.id;
    const bool busy = !players_.empty();
    std::string lite = build;
    if (ready) lite = actionFiles_->current ? strings::actionsCurrent : strings::actionsReady;
    else if (status == Availability::Local) lite = strings::actionsLocal+native::pipeline::buildLabel(actionBuild_);
    else if (status != Availability::Unavailable)
        lite = std::string(status == Availability::Current ? strings::actionsCurrent : strings::actionsAvailable)
             + strings::buildSeparator + build;
    panel(left,body,content,214);
    item(left,body+1,content,Symbol::Host,strings::actionsApp,lite);
    rule(left+1,body+71,content-2);
    using actions::RuntimeStatus;
    const auto runtime=runtimeCheck_.status;
    const bool runtimeUpdate=runtime==RuntimeStatus::Update && !packageApplied_ && !paired;
    std::string support=standalone ? strings::actionsNotBundled : ready ? strings::actionsReady :
        actionBuild_.noRuns ? strings::actionsNoPair : build;
    if (paired) support=strings::actionsReady;
    else if (packageApplied_) support=strings::actionsApplied;
    else if (runtimeUpdate) support=strings::actionsAvailable;
    else if (runtime==RuntimeStatus::NeedsApp) support=strings::runtimeNeedsLite;
    else if (runtime==RuntimeStatus::Current) support=strings::actionsCurrent;
    else if (runtime==RuntimeStatus::LocalPreview) support="Local preview";
    else if (runtime==RuntimeStatus::Unavailable && !actionBuild_.support.id) support=strings::actionsMissing;
    item(left,body+72,content-167,Symbol::Install,strings::actionsPair,support);
    if (runtimeUpdate && !busy) {
        button(right-154,body+88,140,strings::updateKiki,[this] {
            if (!confirmPrompt(strings::runtimeConfirm+showPath(host_.plugins/"kiki"),strings::updateKiki)) return;
            stopMonitor();
            start(strings::updatingKiki,Page::Actions,[this](Task &task,std::wstring &why) {
                packageApplied_=updateSupport(runtimeCheck_.offer,host_,changed_,task,why);
                return packageApplied_;
            });
            scheduleUpdates(runtime_updates::intervalSeconds);
        });
    }
    rule(left+1,body+142,content-2);
    using Comparison = vpx::RevisionComparison;
    std::string detail = host_.executable.empty() ? strings::actionsNoHost : strings::actionsMissing;
    if (vpxBuild_.run) {
        detail = utf8(host_.version)+strings::buildSeparator;
        if (vpxBuild_.comparison==Comparison::Older)
            detail += strings::vpxAvailable+utf8(vpxBuild_.candidate.versionLabel);
        else detail += vpxBuild_.comparison==Comparison::Newer ? strings::vpxNewer : strings::actionsCurrent;
    }
    item(left,body+143,content-167,Symbol::File,strings::vpxName,detail);
    if (!busy && vpxBuild_.comparison==Comparison::Older) {
        button(right-154,body+159,140,strings::vpxUpdate,[this] {
            const auto message=strings::vpxUpdateConfirm+utf8(vpxBuild_.candidate.versionLabel)+
                               strings::vpxUpdateFolder+showPath(host_.executable.parent_path());
            if (!confirmPrompt(message,strings::vpxUpdate)) return;
            start(strings::vpxUpdateHeading,Page::Actions,[this](Task &task,std::wstring &why) {
                return actions::updateVpx(vpxBuild_,host_,task,why);
            });
        });
    }
    notice(379,busy ? strings::actionsClosePlayer : runtimeUpdate ? strings::runtimeReview :
           actionBuild_.noRuns ? strings::actionsNoRunsHint :
           status == Availability::Unavailable ? strings::actionsPartial :
           status == Availability::Current ? strings::actionsCurrentHint :
           paired ? strings::actionsKeepVpxClosed :
           standalone && !ready && host_.hasKiki ? "Lite will also download matching VPX support if the runtime changes." :
           standalone ? strings::actionsStandalone : !ready ? strings::actionsHint : host_.hasKiki ? strings::actionsKeepVpxClosed : strings::actionsUseSetup);
    if (status == Availability::Unavailable || status == Availability::Current) return;
    if (!ready) {
        const auto label = !standalone ? strings::actionsDownload :
            status == Availability::Local ? strings::actionsLiteOnly : strings::actionsUpdate;
        button(right-172,footer,172,label,[this] {
            start(strings::actionsDownloading,Page::Actions,[this](Task &task,std::wstring &why) {
                auto files = std::make_unique<actions::Download>();
                if (!actions::download(actionBuild_,*files,task,why) || task.cancelled ||
                    !actions::prepareSupport(actionBuild_,host_,*files,task,why) || task.cancelled) return false;
                actionFiles_ = std::move(files);
                return true;
            });
        },Style::Primary,Symbol::Download);
        return;
    }
    if (busy) return;
    if (!paired && !standalone && host_.hasKiki && !packageApplied_ &&
        (runtime==RuntimeStatus::NotInstalled || runtime==RuntimeStatus::Unavailable)) {
        button(right-154,body+88,140,strings::updateKiki,[this] {
            start(strings::updatingKiki,Page::Actions,[this](Task &task,std::wstring &why) {
                packageApplied_ = updateSupport(actions::packageOffer(actionBuild_,*actionFiles_),
                                                host_,changed_,task,why);
                return packageApplied_;
            });
        });
    }
    if (!actionFiles_->current) {
        button(right-214,footer,214,strings::actionsRestart,[this] {
            const auto confirm = !actionFiles_->supportRoot.empty() ?
                "Close Visual Pinball first. Install Lite and its matching plugin and runtime together, then restart Lite?" :
                hasBundle() && !actionBuild_.support.id ?
                strings::actionsConfirmWithoutBundle : strings::actionsConfirm;
            if (!confirmPrompt(confirm,strings::actionsRestart)) return;
            std::wstring why;
            if (!actions::applyWithSupport(*actionFiles_,host_,
                    [this](auto &error){return actions::restart(*actionFiles_,error);},why)) { fail(why); return; }
            hide();
        },Style::Primary,Symbol::Retry);
    }
}
#endif

void Wizard::checkPlugin() {
    Installation found;
    std::wstring reason;
    if (!inspectHost(host_.executable,found,reason)) { fail(reason); return; }
    host_.hasKiki = found.hasKiki;
    go(Page::Home);
}
} // namespace kiki::lite::ui
