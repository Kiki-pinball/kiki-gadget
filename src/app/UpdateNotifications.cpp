#include "LaunchpadStyle.h"
#include "app/GadgetVersionText.h"
#include "platform/windows/style/ControlSurface.h"
#include "GameUpdates.h"
#include "UpdateChecklist.h"
#include "modules/updates/sources/RuntimeUpdates.h"
#include "modules/updates/sources/FeedAccess.h"
#include "core/ProductEdition.h"
#include "modules/download_accounts/GoogleDriveFiles.h"
#include "modules/game_import/package/Package.h"
#include "PublisherKey.h"
#include "modules/runtime/packages/NativeBackendUpdate.h"
#include <stdexcept>
#include "modules/updates/download/Download.h"
#include <filesystem>

namespace kiki::gadget_app {
namespace {
namespace available = native::update_availability;
using available::Kind;
using available::Offer;
unsigned sourceBit(Kind kind) { return 1u << static_cast<unsigned>(kind); }
std::wstring notificationFile(const AppState *state) {
    return (fs::path(state->paths.configDirectory) / L"update-notifications.ini").wstring();
}
std::wstring keyFor(const std::wstring &text) {
    std::string digest;
    native::update::sha256Bytes(native::utf8(text), &digest);
    return native::wide(digest);
}
bool dismissed(const std::wstring &file, const Offer &offer) {
    return GetPrivateProfileIntW(L"dismissed", keyFor(available::dismissalToken(offer)).c_str(), 0, file.c_str()) != 0;
}
bool verifyMembership(native::google_drive::Session &session, const std::atomic<bool> &cancel) {
    const auto account = session.account();
    std::wstring error;
    bool needsSignIn = false;
    return !cancel && account.signedIn && session.checkMembership(&error, &needsSignIn) &&
        !cancel && session.account().name == account.name;
}

AvailableUpdates checkSoftware(const checklist::Source &input, checklist::Catalog *catalog,
    const std::atomic<bool> &cancel, bool manual, bool member = false,
    const update_preview::Progress &progress = {}) {
    const auto &vpx = input.vpx;
    const auto &dataRoot = input.data;
    AvailableUpdates result;
    std::wstring error;
    native::update::BoundLink link;
    native::update::Contract contract;
    std::string envelope;
    const std::vector<std::uint8_t> key(native::kEmbeddedPublisherPublicKey.begin(), native::kEmbeddedPublisherPublicKey.end());
    // An edition without public updates never contacts the public app, runtime
    // or plugin sources. Shared Library access is independent.
    const bool publicUpdates=kiki::product::edition.publicUpdates;
    const bool pipeline=publicUpdates && catalog && native::pipeline::usePipelineUpdates(input.feed);
    // An edition with its own update source asks it instead, at the same cadence.
    // The background check reuses the membership it has just verified; a
    // manual check verifies it again.
    if (edition_update::available() && catalog && !cancel) {
        if (progress) progress({L"Checking Gadget releases",{}});
        auto &offer=catalog->edition;
        std::vector<std::wstring> notes;
        offer=edition_update::check({dataRoot,{},vpx,manual ? std::optional<bool>() : std::optional<bool>(member),
                                     [&](const std::wstring &text){notes.push_back(L"Gadget update: "+text);}},cancel);
        result.messages.insert(result.messages.end(),notes.begin(),notes.end());
        if (offer.checked) result.checkedSources |= sourceBit(Kind::Gadget);
        else if (!cancel) result.messages.push_back(L"Gadget update check: "+offer.detail);
        if (offer.newer()) {
            const auto version=native::wide(offer.version);
            result.offers.push_back({Kind::Gadget, L"gadget", version+offer.label});
        }
    }
    if (progress && publicUpdates) progress({L"Checking Gadget builds",{}});
    if (pipeline && !cancel) {
        // Compare manual build numbers even when the release version is unchanged.
        if (native::pipeline::latest(catalog->gadgetBuild, {}, cancel))
            result.checkedSources |= sourceBit(Kind::Gadget);
        else if (!cancel)
            result.messages.push_back(L"Could not check the latest Gadget build.");
    }
    // Runtime releases are independent of the portable app run. A runtime
    // feed must never offer a replacement for a development application.
    if (progress && publicUpdates) progress({L"Checking the signed update feed",{}});
    const auto feed=publicUpdates && catalog && (pipeline || native::runtime_updates::hasPrivateFeed())
        ? native::runtime_updates::feedFor(input.feed,!catalog->gadgetBuild.releasePage.empty()) : input.feed;
    const bool signedApp=!pipeline && feed==input.feed;
    if (publicUpdates && !cancel && native::update::parseSignedFeedLink(feed, &link, &error) &&
        native::feed_access::download(link.requestUrl, 128*1024, &envelope, &error,
                                      pipeline ? &catalog->gadgetBuild : nullptr) &&
        (link.envelopeSha256.empty()
            ? native::update::verifySignedFeedContract(envelope, key, &contract, &error)
            : native::update::verifySignedContract(envelope, link.envelopeSha256, key, &contract, &error))) {
        if (signedApp) result.checkedSources |= sourceBit(Kind::Gadget);
        if (signedApp && available::newerGadget(native::wide(contract.releaseVersion), native::wide(KIKI_GADGET_VERSION))) {
            for (const auto &component : contract.components) {
                if (component.id != "kiki-gadget") continue;
                result.offers.push_back({Kind::Gadget, L"gadget", native::wide(contract.releaseVersion)});
            }
        }
        const auto *package = native::vpx_package_source::selectedPackage(contract, native::vpx_package_source::Channel::Stable);
        if (package && !contract.vpxPackageFiles.empty() && !vpx.empty()) {
            using native::runtime_updates::Status;
            if (progress) progress({L"Checking the installed plugin and emulator",{}});
            native::runtime_updates::Receipt installed;
            const auto status=native::runtime_updates::compare(fs::path(vpx).parent_path()/L"plugins/kiki",
                contract,manual,native::wide(KIKI_GADGET_VERSION),installed);
            if (cancel) return result;
            if (catalog) catalog->installed=std::move(installed);
            if (status==Status::Unavailable)
                result.messages.push_back(L"Could not compare the signed runtime with the installation receipt.");
            else {
                result.checkedSources |= sourceBit(Kind::Plugin);
                if (catalog && status==Status::LocalPreview)
                    catalog->model.items[native::update_preview::Plugin].status=
                        catalog->model.items[native::update_preview::Stern].status=L"Local preview";
                result.messages.push_back(status==Status::LocalPreview ? L"Keeping the local preview pair for this version." :
                    status==Status::Current ? L"Plugin and runtime are current." :
                    status==Status::NeedsApp ? L"Runtime update requires a newer Gadget." :
                    L"Plugin or runtime update available.");
            }
            if (status==Status::Update || status==Status::NeedsApp)
                result.offers.push_back({Kind::Plugin,L"plugin:"+vpx,native::wide(package->sha256)});
        }
        if (catalog) {
            std::string digest;
            if (!native::update::sha256Bytes(envelope,&digest)) throw std::runtime_error("Cannot bind update feed");
            catalog->acceptedFeed=link.requestUrl+L"#sha256="+native::wide(digest);
            catalog->envelope=std::move(envelope);
            catalog->contract=std::move(contract);
        }
    } else if (publicUpdates && !cancel) result.messages.push_back((signedApp ? L"Gadget/plugin update check: " : L"Runtime update check: ") + error);
    if (progress && *native::google_drive::kGatewayUrl)
        progress({L"Checking Shared Library access and runtimes",{}});
    // A saved identity is not a grant. The gateway still checks each listing
    // and file separately for every account.
    native::google_drive::Session session(dataRoot);
    const auto account = session.account();
    const bool sharedAccess = account.signedIn && (manual ? verifyMembership(session, cancel) : member);
    if (cancel || account.name != session.account().name) return result;
    if (!cancel && catalog) {
        const auto settings = (fs::path(input.config).parent_path()/L"update-notifications.ini").wstring();
        catalog->sharedAccess = sharedAccess;
        catalog->manual = manual;
        checklist::inspect(input,*catalog,result,cancel,progress);
        for(const auto &offer:result.offers) {
            if (!dismissed(settings,offer)) continue;
            using namespace native::update_preview;
            if (offer.kind==Kind::Plugin) catalog->model.items[Plugin].muted=catalog->model.items[Stern].muted=true;
            if (offer.kind==Kind::Gadget) catalog->model.items[Gadget].muted=true;
        }
        auto saved=catalog->model;
        update_preview::loadChoices(fs::path(settings).parent_path().wstring(),saved);
        result.checklistAlert=saved.alert();
    }
    return result;
}
} // namespace

checklist::Model checklist::discover(const Source &input,Catalog &catalog,const std::atomic<bool> &cancel,
                                     const update_preview::Progress &progress) {
    catalog=Catalog{};
    checkSoftware(input, &catalog, cancel, true, false, progress);
    return catalog.model;
}

AvailableUpdates checkComponentFeed(const std::wstring &feed, const std::wstring &data,
                                    const std::atomic<bool> &cancel) {
    return checkSoftware({data, {}, {}, feed, {}}, nullptr, cancel, true);
}

void setSharedAccess(AppState *state, bool verified) {
    if (state->sharedAccess == verified) return;
    if (!verified) {
        state->availableUpdateCheck.cancel();
        state->checklistAlert.reset();
    }
    state->sharedAccess = verified;
    showLaunchpad(state);
    invalidateAvailableUpdateBadges(state);
}

bool setUpdateNotifications(AppState *state, bool enabled) {
    const bool previous = state->workbench.updateNotifications;
    state->workbench.updateNotifications = enabled;
    std::wstring error;
    if (!native::workbench::saveSettings(state->paths, state->workbench, &error)) {
        state->workbench.updateNotifications = previous;
        native::notice::show(state->window, error.c_str(), L"Could not save update preferences", MB_OK | MB_ICONERROR);
        return false;
    }
    state->availableUpdateCheck.cancel();
    state->availableUpdates.clear();
    state->checklistAlert.reset();
    state->nextAvailableUpdateCheck = 0;
    showLaunchpad(state);
    invalidateAvailableUpdateBadges(state);
    return true;
}
void appendUpdateNotificationsMenu(AppState *state, HMENU menu) {
    AppendMenuW(menu, MF_STRING, kToggleUpdateNotifications, state->workbench.updateNotifications
        ? L"Turn off all update notifications" : L"Turn on update notifications");
}
bool hasAvailableUpdates(const AppState *state) {
    return state && state->workbench.updateNotifications &&
        state->checklistAlert.value_or(!state->availableUpdates.empty());
}
void invalidateAvailableUpdateBadges(AppState *state) {
    if (!state || !IsWindowVisible(state->window) || IsIconic(state->window)) return;
    BOOL motion=FALSE;
    if (hasAvailableUpdates(state) && !highContrastEnabled() &&
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&motion,0) && motion)
        SetTimer(state->window,update_preview::PulseTimer,100,nullptr);
    else KillTimer(state->window,update_preview::PulseTimer);
    // Availability changes the header label layout as well as its icon.
    if (const auto window=GetDlgItem(state->window,IdSimpleUpdate)) InvalidateRect(window,nullptr,FALSE);
}
void serviceAvailableUpdates(AppState *state) {
    if (state->startupLoading || state->checklistOpen) return;
    if (!state->pendingPluginUpdateChecked && !state->guidedSetupActive && !state->closeDeadline &&
        !state->vpxSetupRunning.load() && !state->updateWorkRunning.load()) {
        state->pendingPluginUpdateChecked = true;
        wchar_t minimum[64]{};
        GetPrivateProfileStringW(L"updates", L"resume-plugin-after", L"", minimum, 64, state->paths.configFile.c_str());
        // Markers written by earlier builds may carry a leading "v".
        const wchar_t *required = *minimum == L'v' || *minimum == L'V' ? minimum + 1 : minimum;
        const auto host = findVpxExecutable(state);
        const bool mismatch = !host.empty() && native::runtime_updates::needsMatchingRuntime(
            fs::path(host).parent_path() / L"plugins/kiki");
        if (native::update_policy::validReleaseVersion(required) && !available::newerGadget(required, native::wide(KIKI_GADGET_VERSION))) {
            WritePrivateProfileStringW(L"updates", L"resume-plugin-after", nullptr, state->paths.configFile.c_str());
            if (!mismatch) {
                updateLatestVpxPackage(state, false, false);
                return;
            }
        }
        if (mismatch) {
            offerRuntimeInstallationRecovery(state,
                L"This Gadget and the Public runtime in the following folder were built for different releases.\r\n" +
                native::vpxsetup::pluginDirectory(host));
            return;
        }
    }
    try {
        if (auto result = state->availableUpdateCheck.take()) {
            state->checklistAlert = result->checklistAlert;
            const auto settings = notificationFile(state);
            auto &offers = state->availableUpdates;
            offers.erase(std::remove_if(offers.begin(), offers.end(), [&](const auto &offer) {
                return (result->checkedSources & sourceBit(offer.kind)) != 0;
            }), offers.end());
            for (const auto &offer : result->offers)
                if (!dismissed(settings, offer)) offers.push_back(offer);
            for (const auto &message : result->messages) state->log.write(L"[updates-available] " + message);
            state->log.write(L"[updates-available] software_sources=" + std::to_wstring(result->checkedSources));
            showLaunchpad(state);
            invalidateAvailableUpdateBadges(state);
        }
    } catch (const std::exception &) { state->log.write(L"[updates-available] Background check failed; retrying later."); }

    // Membership controls the library UI even with notifications off. Publish
    // it before fetching the software feed or any optional system catalogs.
    std::optional<bool> member;
    try {
        if (auto result = state->sharedAccessCheck.take()) member = *result;
    } catch (const std::exception &) { member = false; }
    if (member.has_value()) {
        setSharedAccess(state, *member);
        state->log.write(*member ? L"[shared-library] Membership verified." : L"[shared-library] No verified membership.");
        if (state->workbench.updateNotifications) {
            state->availableUpdateCheck.request([input = checklist::softwareSource(state), verified = *member](const auto &cancel) {
                checklist::Catalog catalog;
                return checkSoftware(input, &catalog, cancel, false, verified);
            });
        }
    }
    if (state->sharedAccessCheck.busy() || state->availableUpdateCheck.busy() ||
        GetTickCount64() < state->nextAvailableUpdateCheck ||
        state->vpxSetupRunning.load() || state->updateWorkRunning.load()) return;
    // With notifications disabled only the existing membership refresh is due.
    const auto seconds=state->workbench.updateNotifications ? native::runtime_updates::intervalSeconds : 6u*60*60;
    state->nextAvailableUpdateCheck = GetTickCount64() + 1000ULL*seconds;
    state->sharedAccessCheck.request([data = state->paths.dataRoot](const auto &cancel) {
        native::google_drive::Session session(data);
        return verifyMembership(session, cancel);
    });
}
void completeAvailableUpdate(AppState *state, Kind kind, const std::wstring &identity,
    const std::wstring &revision) {
    if (!state || identity.empty() || revision.empty()) return;
    // Discard checks that observed the installation before this successful update.
    state->availableUpdateCheck.cancel();
    state->checklistAlert = false;
    state->nextAvailableUpdateCheck = 0;
    if (kind == Kind::Plugin) available::removePluginOffers(state->availableUpdates, identity);
    else available::removeCompleted(state->availableUpdates,kind,identity,revision);
    showLaunchpad(state);
    invalidateAvailableUpdateBadges(state);
}
} // namespace kiki::gadget_app
