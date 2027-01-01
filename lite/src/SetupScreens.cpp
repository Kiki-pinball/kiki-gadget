#include "Wizard.h"
#include "Strings.h"
#include "Widgets.h"
#include "modules/vpx/setup/VpxRelease.h"
#include "platform/ImportFile.h"

#include <FL/filename.H>

namespace kiki::lite::ui {
using namespace native;
namespace vpx = visual_pinball_update;

void Wizard::openGuide() {
    fl_open_uri(strings::createTableUrl);
}

void Wizard::chooseHost() {
#if defined(__APPLE__)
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
         strings::downloadVpxPrefix + utf8(vpx::kRelease) + ".",
         [this] { chooseParent(); },found ? Style::Route : Style::FirstRoute);
    card(left,y+94,content,Symbol::Host,found ? strings::chooseAnother : strings::useExisting,
         utf8(hostSelectionHint()),[this] { chooseHost(); });
    if (!includedPlugins().empty() && host_.executable.empty())
        button(right-187,footer,187,strings::gameLibrary,[this] { go(Page::Games); },Style::Primary,Symbol::Next);
    if (!host_.executable.empty()) back(Page::Home);
#if defined(KIKI_LITE_MEMBER_UPDATES)
    else button(left,footer,187,strings::actionsTitle,[this]{checkMembers();},Style::Plain,Symbol::Download);
#elif defined(KIKI_LINUX_UPDATES)
    else button(left,footer,187,strings::actionsTitle,[this]{checkLinux();},Style::Plain,Symbol::Download);
#endif
}

void Wizard::install() {
    setupTitle(Symbol::Download,strings::guidedSetup,strings::installIntro);
    panel(left,body,content,72);
    item(left,body+1,content-110,Symbol::Folder,strings::installFolder,
         showPath(parent_ / io::path(hostFolderName())));
    button(right-106,body+17,91,strings::change,[this] { chooseParent(); });
    notice(body+90,strings::installHint,Symbol::Shield);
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
    } else if (hasBundle() || !includedPlugins().empty()) {
        item(left,body+143,content-152,Symbol::Install,strings::bundledTitle,strings::bundledHint,amber);
        button(right-144,body+159,128,strings::installKiki,[this] {
            start(strings::installingKiki,Page::Home,[this](Task &task, std::wstring &why) {
                return installBundledSupport(host_,task,why);
            });
        });
    } else {
        const auto action = strings::chooseFolderKiki;
#ifdef KIKI_LINUX_UPDATES
        const auto detail = strings::linuxLocal;
#else
        const auto detail = strings::copyPlugin;
#endif
        item(left,body+143,content-211,Symbol::Install,strings::installKiki,detail,amber);
        button(right-198,body+159,182,action,[this] { choosePlugin(); });
    }
    if (!saved_)
        notice(379,strings::settingsWarning,
               Symbol::Error,amber);
    else
        notice(379,ready ? strings::readyHint : strings::pluginRequirement);
#if defined(KIKI_LITE_MEMBER_UPDATES)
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
    const auto file = setupPicker_(*this,{strings::chooseExtracted,true});
    if (file.empty()) return;
    if (host_.hasKiki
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
        title("Gadget updates", offer_.label);
        back(Page::Home);
        if (!offer_.stage) return;
        panel(left,body,content,72);
        item(left,body+1,content,Symbol::Folder,strings::updateTarget,showPath(host_.plugins / "kiki"));
        notice(313,strings::updateHint,Symbol::Shield);
        button(right-202,footer,202,"Update and restart",[this] {
            start("Updating Gadget",Page::Home,[this](Task &task,std::wstring &why) {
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


void Wizard::checkPlugin() {
    Installation found;
    std::wstring reason;
    if (!inspectHost(host_.executable,found,reason)) { fail(reason); return; }
    host_.hasKiki = found.hasKiki;
    go(Page::Home);
}
} // namespace kiki::lite::ui
