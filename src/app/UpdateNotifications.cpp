#include "LaunchpadStyle.h"
#include "app/GadgetVersionText.h"
#include "platform/windows/style/ControlSurface.h"
#include "GameUpdates.h"
#include "UpdateChecklist.h"
#include "modules/updates/availability/TableMetadata.h"
#include "modules/updates/availability/UpdateBadge.h"
#include "modules/updates/sources/RuntimeUpdates.h"
#include "modules/updates/sources/FeedAccess.h"
#include "core/ProductEdition.h"
#include "modules/launchpad/backglass/VpsDatabase.h"
#include "modules/launchpad/drive_tables/DriveFolderListing.h"
#include "modules/download_accounts/GoogleDriveFiles.h"
#include "modules/game_import/package/Package.h"
#include "PublisherKey.h"
#include "modules/runtime/packages/NativeBackendUpdate.h"
#include <stdexcept>
#include "modules/updates/download/Download.h"
#include <filesystem>
#include "platform/windows/FileRevision.h"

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
bool tableNotificationsEnabled(AppState *state, const native::TableEntry &table) {
    const auto *preference = kiki::launchpad::dashboard::findPreference(
        state->workbench.dashboardPreferences, table.directory);
    return !preference || preference->updateNotifications;
}
bool inScope(const AppState *state, const Offer &offer, const std::wstring &directory, bool driveOnly) {
    if (!state->sharedAccess && !offer.gameDirectory.empty()) return false;
    if (directory.empty()) return offer.kind == Kind::Gadget || offer.kind == Kind::Plugin;
    return available::forGame(offer, directory) && (!driveOnly || offer.kind == Kind::Drive);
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
    // or plugin sources. Library and game checks below still run.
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
            result.offers.push_back({Kind::Gadget, L"gadget", version+offer.label,
                offer.unfinished ? L"Finish the Gadget update" : L"Gadget " + version,
                offer.unfinished ? offer.detail
                    : L"Gadget, its VPX plugin and runtime update together. Gadget restarts when they are installed.",
                {}, {}, {}});
        }
    }
    if (progress && publicUpdates) progress({L"Checking Gadget builds",{}});
    if (pipeline && !cancel) {
        // Compare manual build numbers even when the release version is unchanged.
        if (native::pipeline::latest(native::pipeline::Edition::Gadget, catalog->gadgetBuild, {}, cancel))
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
        native::feed_access::download(link.requestUrl, 128*1024, &envelope, &error) &&
        (link.envelopeSha256.empty()
            ? native::update::verifySignedFeedContract(envelope, key, &contract, &error)
            : native::update::verifySignedContract(envelope, link.envelopeSha256, key, &contract, &error))) {
        if (signedApp) result.checkedSources |= sourceBit(Kind::Gadget);
        if (signedApp && available::newerGadget(native::wide(contract.releaseVersion), native::wide(KIKI_GADGET_VERSION))) {
            for (const auto &component : contract.components) {
                if (component.id != "kiki-gadget") continue;
                result.offers.push_back({Kind::Gadget, L"gadget", native::wide(contract.releaseVersion),
                    L"Gadget " + native::wide(contract.releaseVersion), native::wide(contract.summary), {}, {}, {}});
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
                result.offers.push_back({Kind::Plugin,L"plugin:"+vpx,native::wide(package->sha256),
                    L"Kiki plugin package",L"A matched plugin and Spike runtime update is available. Your game files and configuration are preserved.",{},{},{}});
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

// Only workers call get() on a pending listing. A click during startup and
// the background check share one request, including its pagination.
native::drive_tables::SharedGameFolders gameFoldersForMember(const std::wstring &dataRoot) {
    return std::async(std::launch::deferred, [dataRoot] {
        native::drive_tables::GameFolderList result;
        try {
            native::google_drive::Session session(dataRoot);
            const auto account = session.account();
            std::vector<native::drive_tables::DriveEntry> entries;
            if (account.signedIn && native::google_drive::listGoogleFolder(
                    std::wstring(native::drive_tables::kKikiRootFolderId), &entries, &result.error) &&
                account.name == session.account().name) {
                result.folders = native::drive_tables::gameFolders(entries);
                return result;
            }
        } catch (const std::exception &) {}
        if (result.error.empty()) result.error = L"Could not read shared table folders.";
        return result;
    }).share();
}

void requestDriveFolders(AppState *state) {
    if (!state->driveFolders.valid()) state->driveFolders = gameFoldersForMember(state->paths.dataRoot);
    state->driveFolderCheck.request([listing = state->driveFolders](const auto &cancel) {
        return !cancel && listing.get().error.empty();
    });
}

struct Game {
    std::wstring title, directory, file;
    native::drive_tables::GameKey key;
    native::drive_tables::SharedGameFolders listing;
};

void checkSpreadsheet(const Game &game, const std::wstring &settings, const std::wstring &revision,
                      const std::atomic<bool> &cancel, AvailableUpdates &result) {
    std::wstring error;
    native::backglass::Database database;
    native::backglass::LoadReport report;
    if (!native::backglass::loadDatabase(&database, &report, &error, [&](auto) { return !cancel.load(); }) || report.stale) {
        if (!cancel) result.messages.push_back(L"Spreadsheet update check: " + (report.stale ? report.fetchError : error));
        return;
    }
    if (cancel) return;
    result.checkedSources |= sourceBit(Kind::Spreadsheet);
    const auto name = fs::path(game.file).filename().wstring();
    const auto metadata = available::readTableMetadata(game.file);
    auto version = available::namedVersion(name).number;
    if (version.empty() && available::version(metadata.version)) version = metadata.version;
    wchar_t recordedVersion[128]{};
    GetPrivateProfileStringW(L"vps-version", keyFor(game.file).c_str(), L"", recordedVersion, 128, settings.c_str());
    wchar_t recordedRevision[256]{};
    GetPrivateProfileStringW(L"vps-revision", keyFor(game.file).c_str(), L"", recordedRevision, 256, settings.c_str());
    const bool receiptMatches = revision == recordedRevision;
    if (*recordedVersion && receiptMatches) version = recordedVersion;
    if (version.empty()) return;
    const auto foldedName = available::folded(name + L" " + metadata.title);
    const auto authors = available::folded(name + L" " + metadata.author);
    // A stored source identity is stronger than filename inference.
    wchar_t source[2048]{};
    GetPrivateProfileStringW(L"vps-source", keyFor(game.file).c_str(), L"", source, 2048, settings.c_str());
    if (!receiptMatches) *source = 0;
    std::vector<const native::backglass::BackglassOption *> candidates;
    for (const auto &entry : database.games) {
        if (cancel) return;
        const auto title = available::folded(entry.name);
        if (title.size() < 4 || foldedName.find(title) == std::wstring::npos) continue;
        for (const auto &release : entry.tables) {
            const bool knownSource = *source ? release.pageUrl == source : (!metadata.website.empty() && release.pageUrl == metadata.website);
            bool match = knownSource || (!*source && !release.authors.empty());
            if (!knownSource) for (const auto &author : release.authors) {
                const auto who = available::folded(author);
                match = match && who.size() >= 3 && (authors.find(who) != std::wstring::npos ||
                    (who == L"vpinworkshop" && authors.find(L"vpw") != std::wstring::npos));
            }
            if (!knownSource && available::folded(name).find(L"mod") != std::wstring::npos) match = false;
            if (match && available::newer(release.version, version)) candidates.push_back(&release);
        }
    }
    // An ambiguous author/title match needs a user choice, not a badge.
    if (candidates.size() != 1) return;
    const auto &release = *candidates.front();
    result.offers.push_back({Kind::Spreadsheet, game.directory + L"|" + release.pageUrl,
        release.version + L"|" + std::to_wstring(release.updatedAtMs), game.title + L" \u2014 VPS update",
        L"Installed " + version + L"; available " + release.version + L". Review the table author's release page before installing.",
        release.pageUrl, game.directory, game.file});
}

void checkDrive(const Game &game, const std::wstring &settings, const std::wstring &revision,
                native::google_drive::Session &session,
                const std::atomic<bool> &cancel, AvailableUpdates &result) {
    std::wstring error;
    const auto &listing = game.listing.get();
    if (cancel) return;
    if (!listing.error.empty()) {
        result.messages.push_back(L"Drive update check: " + listing.error);
        return;
    }
    result.checkedSources |= sourceBit(Kind::Drive);
    const auto &folders = listing.folders;
    const int best = native::drive_tables::bestFolderIndex(folders, game.key);
    if (best < 0) return;
    std::vector<native::drive_tables::DriveEntry> files;
    if (!native::google_drive::listGoogleFolder(folders[best].id, &files, &error)) {
        result.messages.push_back(L"Drive update check: " + error);
        return;
    }
    const auto name = fs::path(game.file).filename().wstring();
    for (const auto &entry : files) {
        if (cancel) return;
        if (entry.folder || !native::drive_tables::sameName(native::google_drive::localFileName(entry), name)) continue;
        native::json::Value metadata;
        if (!session.getJson(std::wstring(native::google_drive::kGatewayUrl) + L"files/" + entry.id, &metadata, &error)) continue;
        const auto *checksum = metadata.find("sha1Checksum");
        if (!checksum || !checksum->isString() || checksum->string().size() != 40) continue;
        std::string local;
        if (cancel) return;
        if (!native::sha1TableFile(game.file, &local, cancel)) continue;
        if (cancel || native::fileRevisionToken(game.file) != revision) return;
        const auto identity = keyFor(game.file + L"|" + entry.id);
        wchar_t baseline[41]{};
        GetPrivateProfileStringW(L"drive-baseline", identity.c_str(), L"", baseline, 41, settings.c_str());
        if (local == checksum->string()) {
            WritePrivateProfileStringW(L"drive-baseline", identity.c_str(), native::wide(local).c_str(), settings.c_str());
        } else if (available::remoteRevisionChanged(local, native::utf8(baseline), checksum->string())) {
            result.offers.push_back({Kind::Drive, game.directory + L"|" + entry.id,
                native::wide(checksum->string()), game.title + L" \u2014 Google Drive update",
                name + L" has been updated on Google Drive. Your installed file still matches the previously checked copy.",
                native::drive_tables::folderPageUrl(folders[best].id), game.directory, game.file});
        }
    }
    for (const auto &offer : native::drive_tables::tableOffers(files)) {
        if (!available::newerTableName(native::google_drive::localFileName(offer.table), name)) continue;
        // Do not offer a file already downloaded beside the selected table.
        std::error_code ec;
        if (fs::is_regular_file(fs::path(game.directory) / native::google_drive::localFileName(offer.table), ec)) continue;
        result.offers.push_back({Kind::Drive, game.directory + L"|" + available::namedVersion(name).family,
            offer.table.id + L"|" + offer.table.name, game.title + L" \u2014 Google Drive update",
            L"Installed: " + name + L"\r\nAvailable: " + offer.table.name,
            native::drive_tables::folderPageUrl(folders[best].id), game.directory, game.file});
        break;
    }
}

AvailableUpdates checkTable(const Game &game, const std::wstring &dataRoot,
                            const std::wstring &settings, const std::atomic<bool> &cancel) {
    AvailableUpdates result;
    native::google_drive::Session session(dataRoot);
    const auto account = session.account();
    if (!verifyMembership(session, cancel)) {
        result.messages.push_back(L"Could not verify Shared Library access.");
        return result;
    }
    result.sharedAccess = true;
    const auto revision = native::fileRevisionToken(game.file);
    if (revision.empty()) {
        result.messages.push_back(L"The selected table could not be read.");
        return result;
    }
    checkSpreadsheet(game, settings, revision, cancel, result);
    if (!cancel && session.account().name == account.name)
        checkDrive(game, settings, revision, session, cancel, result);
    if (cancel || session.account().name != account.name) return {};
    if (native::fileRevisionToken(game.file) != revision) {
        result.offers.clear();
        result.messages.push_back(L"The table changed during the check. Check again after saving.");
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

void clearTableUpdates(AppState *state) {
    state->tableUpdateCheck.cancel();
    state->lastTableUpdate.reset();
    auto &offers = state->availableUpdates;
    offers.erase(std::remove_if(offers.begin(), offers.end(), [](const auto &offer) {
        return !offer.gameDirectory.empty();
    }), offers.end());
}

void setSharedAccess(AppState *state, bool verified) {
    if (!verified) {
        clearTableUpdates(state);
        state->driveFolderCheck.cancel();
        state->driveFolders = {};
    }
    if (state->sharedAccess == verified) return;
    if (!verified) {
        state->availableUpdateCheck.cancel();
        state->checklistAlert.reset();
    }
    state->sharedAccess = verified;
    if (verified) requestDriveFolders(state);
    showLaunchpad(state);
    invalidateAvailableUpdateBadges(state);
}

bool checkSelectedTableUpdates(AppState *state, bool manual) {
    state->tableUpdateCheck.cancel();
    state->lastTableUpdate.reset();
    const auto *table = selectedSimpleTable(state);
    if (state->startupLoading || !table) return false;
    // A member can switch cards before the first poll. The worker always
    // verifies access before starting either table lookup.
    if (!state->sharedAccess && !state->sharedAccessCheck.busy() && state->nextAvailableUpdateCheck) return false;
    if (!manual && (!state->workbench.updateNotifications || !tableNotificationsEnabled(state, *table))) return false;
    const auto file = selectedTableFile(state, *table);
    if (file.empty()) return false;
    if (!state->driveFolders.valid()) state->driveFolders = gameFoldersForMember(state->paths.dataRoot);
    Game game{table->title, table->directory, file, selectedDriveGame(state), state->driveFolders};
    state->tableUpdateCheck.request([game, data = state->paths.dataRoot, settings = notificationFile(state)](const auto &cancel) {
        return TableUpdateResult{game.directory, game.file, checkTable(game, data, settings, cancel)};
    });
    return true;
}

static void finishTableUpdateCheck(AppState *state) {
    auto result = state->tableUpdateCheck.take();
    if (!result) return;
    const auto *table = selectedSimpleTable(state);
    if (!table || !samePath(table->directory, result->directory) ||
        !samePath(selectedTableFile(state, *table), result->file)) return;
    const auto &updates = result->updates;
    setSharedAccess(state, updates.sharedAccess);
    auto &offers = state->availableUpdates;
    offers.erase(std::remove_if(offers.begin(), offers.end(), [&](const auto &offer) {
        return available::forGame(offer, result->directory);
    }), offers.end());
    if (state->workbench.updateNotifications && tableNotificationsEnabled(state, *table)) {
        const auto settings = notificationFile(state);
        for (const auto &offer : updates.offers)
            if (!dismissed(settings, offer)) offers.push_back(offer);
    }
    for (const auto &message : updates.messages) state->log.write(L"[table-updates] " + message);
    state->log.write(L"[table-updates] checked_sources=" + std::to_wstring(updates.checkedSources) +
                     L" matches=" + std::to_wstring(updates.offers.size()));
    if (updates.sharedAccess) state->lastTableUpdate = std::move(result);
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
    state->tableUpdateCheck.cancel();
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
void appendTableUpdateNotificationsMenu(AppState *state, HMENU menu) {
    if (!state->sharedAccess) return;
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    AppendMenuW(menu, MF_STRING, kToggleTableUpdateNotifications, tableNotificationsEnabled(state, *table)
        ? L"Turn off update notifications for this table" : L"Turn on update notifications for this table");
}
void toggleSelectedTableUpdateNotifications(AppState *state) {
    if (!state->sharedAccess) return;
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    const bool enabled = !tableNotificationsEnabled(state, *table);
    const auto previous = state->workbench.dashboardPreferences;
    kiki::launchpad::dashboard::setUpdateNotifications(
        &state->workbench.dashboardPreferences, table->directory, enabled);
    std::wstring error;
    if (!native::workbench::saveSettings(state->paths, state->workbench, &error)) {
        state->workbench.dashboardPreferences = previous;
        native::notice::show(state->window, error.c_str(), L"Could not save update preferences", MB_OK | MB_ICONERROR);
        return;
    }
    if (!enabled) {
        state->tableUpdateCheck.cancel();
        auto &offers = state->availableUpdates;
        offers.erase(std::remove_if(offers.begin(), offers.end(), [&](const auto &offer) {
            return available::forGame(offer, table->directory);
        }), offers.end());
    }
    showLaunchpad(state);
    invalidateAvailableUpdateBadges(state);
}
bool hasAvailableUpdates(const AppState *state, const std::wstring &directory, bool driveOnly) {
    if (!state || !state->workbench.updateNotifications) return false;
    if (directory.empty() && state->checklistAlert) return *state->checklistAlert;
    return std::any_of(state->availableUpdates.begin(), state->availableUpdates.end(),
        [&](const auto &offer) { return inScope(state, offer, directory, driveOnly); });
}
void invalidateAvailableUpdateBadges(AppState *state) {
    if (!state || !IsWindowVisible(state->window) || IsIconic(state->window)) return;
    BOOL motion=FALSE;
    if (hasAvailableUpdates(state) && !highContrastEnabled() &&
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&motion,0) && motion)
        SetTimer(state->window,update_preview::PulseTimer,100,nullptr);
    else KillTimer(state->window,update_preview::PulseTimer);
    // Availability changes the header label layout as well as its icon.
    for (int id : {static_cast<int>(IdSimpleUpdate), kMaintainDriveTables, kMaintainGameUpdates})
        if (const auto window=GetDlgItem(state->window,id)) InvalidateRect(window,nullptr,FALSE);
    invalidateGameUpdateBadges(state);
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
        finishTableUpdateCheck(state);
    } catch (const std::exception &) {
        state->log.write(L"[table-updates] Could not check the selected table.");
    }
    if (const auto ready = state->driveFolderCheck.take()) {
        state->log.write(*ready ? L"[shared-library] Table folders ready." : L"[shared-library] Table folders unavailable.");
        showLaunchpad(state);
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
        if (*member && state->sharedAccess && !state->driveFolderCheck.busy()) {
            state->driveFolders = {};
            requestDriveFolders(state);
        }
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
    if (kind == Kind::Spreadsheet || kind == Kind::Drive) {
        state->tableUpdateCheck.cancel();
        state->lastTableUpdate.reset();
    } else {
        state->availableUpdateCheck.cancel();
        state->checklistAlert = false;
        state->nextAvailableUpdateCheck = 0;
    }
    if (kind == Kind::Plugin) available::removePluginOffers(state->availableUpdates, identity);
    else available::removeCompleted(state->availableUpdates,kind,identity,revision);
    showLaunchpad(state);
    invalidateAvailableUpdateBadges(state);
}
void completeDriveTableUpdates(AppState *state, const std::wstring &directory, const std::wstring &path) {
    std::string hash;
    if (!native::sha1File(path,&hash)) return;
    const auto name=fs::path(path).filename().wstring();
    const auto offers=state->availableUpdates;
    for (const auto &offer : offers)
        if (available::installedDriveTable(offer,directory,name,native::wide(hash)))
            completeAvailableUpdate(state,offer.kind,offer.identity,offer.revision);
}
RECT availableUpdateBadgeRect(RECT bounds, UINT dpi) {
    return available::badgeRect(bounds, dpi);
}
void paintAvailableUpdateBadge(AppState *state, HDC dc, RECT bounds) {
    available::paintBadge(dc,bounds,state->dpi,
        native::tool_theme::updateBadgeForPalette(state->workbench.launchpadPalette),highContrastEnabled());
}
void paintGameUpdateButton(AppState *state, const DRAWITEMSTRUCT *item) {
    const bool contrast = highContrastEnabled();
    const auto *table = selectedSimpleTable(state);
    const bool pending = table && hasAvailableUpdates(state, table->directory);
    const auto colors = launchpadColors(state);
    const auto fill = pending ? native::tool_theme::updateBadgeForPalette(state->workbench.launchpadPalette)
                              : colors.button;
    const auto ink = pending ? native::ui_style::color::primaryText : colors.text;
    if (!contrast && native::ui_style::drawAction(*item, colors.group,
            native::ui_style::surface_style::actionFill(fill, ink, item->itemState & ODS_SELECTED),
            pending ? fill : colors.line, ink, pending)) return;
    available::paintUpdateButton(item->hDC, item->rcItem, state->dpi, state->smallFont,
        fill, contrast,
        (item->itemState & ODS_SELECTED) != 0, (item->itemState & ODS_FOCUS) != 0,
        ink);
}
bool showAvailableUpdates(AppState *state, const std::wstring &directory, bool driveOnly) {
    if (!state->workbench.updateNotifications) return false;
    std::vector<Offer> offers;
    for (const auto &offer : state->availableUpdates) if (inScope(state, offer, directory, driveOnly)) offers.push_back(offer);
    return reviewGameUpdates(state, directory, offers);
}
bool reviewGameUpdates(AppState *state, const std::wstring &directory, const std::vector<Offer> &offers) {
    if (offers.empty()) return false;
    // One release at a time keeps the existing accessible choice dialog bounded.
    size_t index = 0;
    for (;;) {
        const auto offer = offers[index];
        if (!offer.gameDirectory.empty() && !state->sharedAccess) return false;
        const native::choice::Item primary = offer.kind == Kind::Spreadsheet
            ? native::choice::Item{1, L"Open update in browser", L"Opens the table's update page in your default web browser"}
            : offer.kind == Kind::Drive
            ? native::choice::Item{1, L"Browse Drive updates", L"Choose and download a table update inside Gadget"}
            : native::choice::Item{1, offer.kind == Kind::Gadget ? L"Update Gadget" : L"Update plugin package",
                L"Review and install this update inside Gadget"};
        std::vector<native::choice::Item> choices{primary,
             {2, L"Stop reminding me about this update", L"A later release will notify you again"},
             {3, directory.empty() ? L"Check for updates" : offer.kind == Kind::Drive
                ? L"Browse available Drive tables" : L"Open VPS spreadsheet in browser",
                directory.empty() ? L"Open Gadget's update check" : offer.kind == Kind::Drive
                ? L"Open the table browser inside Gadget" : L"Opens the VPS spreadsheet in your default web browser"}};
        if (offers.size() > 1) choices.push_back(
            {4, L"Next update", std::to_wstring(index+1) + L" of " + std::to_wstring(offers.size())});
        choices.push_back({5, L"Not now", L"Close without installing"});
        native::choice::Verification stopAll{L"Turn off all update notifications - never remind me again", false};
        const int action = native::choice::show(state->window, L"Update available", offer.title, offer.detail,
            choices, 1, dialogTheme(state), &stopAll);
        if (action == 0) return true;
        if (stopAll.checked && !setUpdateNotifications(state, false)) return true;
        if (action == 5 || (action == 4 && stopAll.checked)) return true;
        if (action == 3) {
            if (directory.empty()) return false;
            if (offer.kind == Kind::Drive) {
                if (state->runtime->running() || state->managedVpxProcess) native::notice::show(state->window,
                    L"Finish the running game before replacing its table.", L"Game is running", MB_OK | MB_ICONINFORMATION);
                else showSelectedGameDriveTables(state);
            }
            else ShellExecuteW(state->window, L"open", native::backglass::kVpsSpreadsheetUrl, nullptr, nullptr, SW_SHOWNORMAL);
            return true;
        }
        if (action == 4) { index = (index+1)%offers.size(); continue; }
        if (action == 2) {
            if (!WritePrivateProfileStringW(L"dismissed", keyFor(available::dismissalToken(offer)).c_str(), L"1", notificationFile(state).c_str())) {
                native::notice::show(state->window, L"The reminder preference could not be saved. Try again after checking the configuration folder is writable.", L"Could not save preference", MB_OK | MB_ICONERROR);
                return true;
            }
            auto &current = state->availableUpdates;
            current.erase(std::remove_if(current.begin(), current.end(), [&](const auto &value) {
                return available::dismissalToken(value) == available::dismissalToken(offer);
            }), current.end());
            showLaunchpad(state);
            invalidateAvailableUpdateBadges(state);
            return true;
        }
        if (offer.kind == Kind::Gadget && edition_update::available()) showUpdateChecklist(state);
        else if (offer.kind == Kind::Gadget) beginUpdateWork(state, false, UpdateScope::Frontend);
        else if (offer.kind == Kind::Plugin) updateLatestVpxPackage(state);
        else if (offer.kind == Kind::Drive) {
            if (state->runtime->running() || state->managedVpxProcess) native::notice::show(state->window,
                L"Finish the running game before replacing its table.", L"Game is running", MB_OK | MB_ICONINFORMATION);
            else showSelectedGameDriveTables(state);
        }
        else ShellExecuteW(state->window, L"open", offer.url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return true;
    }
}
} // namespace kiki::gadget_app
