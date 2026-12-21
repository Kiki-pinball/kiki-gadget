#include "KikiGadgetOperations.h"
#include "modules/diagnostics/led_replay/PreviousRuntime.h"
#include "core/ProductEdition.h"
#include "modules/updates/sources/PipelineUpdate.h"

#include "modules/updates/policy/ReleaseVersionGuard.h"
#include "modules/updates/policy/ReleaseVersionStore.h"
#include "modules/updates/policy/InstalledBuildEligibility.h"

namespace kiki::gadget_app {

bool readBinaryFile(const std::wstring &path,
                    std::vector<std::uint8_t> *bytes, std::wstring *error) {
    bytes->clear();
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        if (error)
            *error = L"Cannot read publisher key " + path + L": " +
                     kiki::native::windowsError(GetLastError());
        return false;
    }
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(file, &size) && size.QuadPart > 0 &&
              size.QuadPart <= 64 * 1024;
    if (ok) {
        bytes->resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        ok = ReadFile(file, bytes->data(), static_cast<DWORD>(bytes->size()),
                      &read, nullptr) && read == bytes->size();
    }
    CloseHandle(file);
    if (!ok && error)
        *error = L"The publisher key is empty, too large, or unreadable: " + path;
    return ok;
}

std::wstring updateTarget(const AppState &state,
                          const kiki::native::update::Component &component) {
    if (component.id == "kiki-gadget")
        return state.paths.executable;
    if (component.id == "kiki-runtime") {
        if (state.setupSelections.runtimeWasSelected())
            return state.setupSelections.selectedRuntimeLibrary;
        if (state.probe.ready && !state.probe.path.empty()) return state.probe.path;
    }
    if (component.id == "vpx-plugin" &&
        !state.setupSelections.selectedVpxExecutable.empty()) {
        const std::wstring selected = kiki::native::joinPath(
            kiki::native::directoryOf(
                state.setupSelections.selectedVpxExecutable),
            std::wstring(L"plugins\\kiki\\") + kiki::product::edition.widePlugin);
        if (kiki::native::regularFile(selected)) return selected;
    }
    return kiki::native::joinPath(
        kiki::native::directoryOf(state.paths.applicationDirectory),
        kiki::native::wide(component.file.name));
}

bool componentMatchesScope(const kiki::native::update::Component &component,
                           UpdateScope scope) {
    // Standalone DLL components lack the matched package's CPU provenance.
    // Both plugin and runtime must go through the verified VPX package.
    (void)scope;
    return component.id == "kiki-gadget";
}

const wchar_t *updateScopeName(UpdateScope scope) {
    switch (scope) {
        case UpdateScope::Frontend: return L"frontend";
        case UpdateScope::All: return L"bundle";
    }
    return L"update";
}

void removePendingDirectory(const fs::path &pending,
                            const fs::path &updates) {
    if (pending.parent_path() != updates ||
        pending.filename().wstring().rfind(L"pending-", 0) != 0)
        return;
    std::error_code ignored;
    fs::remove_all(pending, ignored);
}

std::wstring updateId() {
    SYSTEMTIME time{};
    GetSystemTime(&time);
    wchar_t value[96]{};
    swprintf_s(value, L"%04u%02u%02u%02u%02u%02u-%lu-%llu", time.wYear,
               time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond,
               static_cast<unsigned long>(GetCurrentProcessId()),
               static_cast<unsigned long long>(GetTickCount64()));
    return value;
}

bool startUpdateHelper(const std::wstring &helper,
                       const std::wstring &journal, DWORD parent,
                       const std::wstring &workingDirectory,
                       std::wstring *error) {
    std::wstring command = L"\"" + helper + L"\" --apply-product-update \"" +
        journal + L"\" --wait-pid " + std::to_wstring(parent);
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(helper.c_str(), mutableCommand.data(), nullptr, nullptr,
                        FALSE, CREATE_NO_WINDOW, nullptr,
                        workingDirectory.c_str(), &startup, &process)) {
        if (error)
            *error = L"Cannot start the native update helper: " +
                     kiki::native::windowsError(GetLastError());
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

bool stageVerifiedUpdate(AppState *state,
                         const kiki::native::update::Contract &contract,
                         const std::string &envelope, bool includeVpxPackage,
                         bool deferRestart, UpdateCheckSummary *summary,
                         std::wstring *message, std::wstring *error,
                         const UpdateProgressCallback &progress) {
    using namespace kiki::native::update;
    if (state->updateCancelRequested.load()) return false;
    // Downgrade protection also holds at the seam that changes the disk,
    // independent of the calling check.
    const std::wstring feedRelease =
        kiki::native::wide(contract.releaseVersion);
    const std::wstring highestAccepted =
        kiki::native::update_policy::effectiveHighWaterMark(
            kiki::native::update_policy::loadHighestAcceptedReleaseVersion(
                state->paths.configFile),
            versionText());
    if (kiki::native::update_policy::classifyFeedReleaseVersion(
            highestAccepted, feedRelease) ==
        kiki::native::update_policy::FeedDecision::Downgrade) {
        if (error)
            *error = L"The update feed offers an older release (" +
                     feedRelease +
                     L") than this installation already has (" +
                     highestAccepted +
                     L"), so it was not installed. No files were changed.";
        state->log.write(L"Refused to stage signed update release " +
                         feedRelease + L": downgrade below accepted release " +
                         highestAccepted + L".");
        return false;
    }
    const auto recordAcceptedRelease = [&]() {
        std::wstring recordError;
        if (kiki::native::update_policy::recordAcceptedReleaseVersion(
                state->paths.configFile, feedRelease, &recordError))
            state->log.write(L"Recorded release " + feedRelease +
                             L" as the highest accepted update release.");
        else if (!recordError.empty())
            state->log.write(recordError);
    };
    UpdateJournal journal;
    journal.applicationExecutable = state->paths.executable;
    for (const Component &component : contract.components) {
        const std::wstring target = updateTarget(*state, component);
        std::string installed;
        if (!sha256File(target, &installed, error)) return false;
        if (!native::update_availability::componentNeedsUpdate(component.id,
                installed, component.file.sha256, feedRelease, versionText())) continue;
        if (!kiki::native::update_policy::installedBuildMayUpdate(
                component, installed)) {
            if (error)
                *error = L"The installed " + kiki::native::wide(component.id) +
                    L" could not be identified for rollback. No files were changed.";
            return false;
        }
        journal.files.push_back(
            {component.id, kiki::native::wide(component.file.name), {}, target,
             installed, component.file.sha256});
        // The runtime this update replaces becomes LED Replay's previous
        // runtime, so the new one can be compared against it.
        if (component.id == "kiki-runtime")
            kiki::native::previous_runtime::setAside(
                state->paths.dataRoot, target,
                [&](const std::wstring &message) { state->log.write(message); });
    }
    if (journal.files.empty()) {
        if (summary) {
            summary->changedComponents = 0;
            summary->preparedHelper.clear();
            summary->preparedJournal.clear();
        }
        recordAcceptedRelease();
        if (message)
            *message = L"Every component in Kiki " +
                       kiki::native::wide(contract.releaseVersion) +
                       L" is already installed.\r\n";
        return true;
    }
    const std::wstring id = updateId();
    const fs::path updates = fs::path(state->paths.updateDirectory).lexically_normal();
    const fs::path pending = updates / (L"pending-" + id);
    const fs::path backup = fs::path(state->paths.backupDirectory) /
                            (L"backup-" + id);
    // A new update supersedes whatever an earlier one left behind: a
    // pending download that never applied and a rollback copy nothing can
    // roll back to any more. Otherwise a failed update's 40 MB stays for
    // every user forever.
    const auto pruneSiblings = [&](const fs::path &directory, const wchar_t *prefix,
                                   const fs::path &keep) {
        std::error_code failure;
        for (const fs::directory_entry &entry : fs::directory_iterator(directory, failure)) {
            if (failure) break;
            if (entry.path() == keep || !entry.is_directory(failure) ||
                entry.path().filename().wstring().rfind(prefix, 0) != 0)
                continue;
            std::error_code ignored;
            if (fs::remove_all(entry.path(), ignored) > 0)
                state->log.write(L"Removed superseded update files: " + entry.path().wstring());
        }
    };
    pruneSiblings(updates, L"pending-", pending);
    pruneSiblings(fs::path(state->paths.backupDirectory), L"backup-", backup);
    if (!CreateDirectoryW(pending.c_str(), nullptr)) {
        if (error)
            *error = L"Cannot create the private update staging directory: " +
                     kiki::native::windowsError(GetLastError());
        return false;
    }
    journal.pendingDirectory = pending.wstring();
    journal.backupDirectory = backup.wstring();
    for (PreparedFile &prepared : journal.files) {
        const auto component = std::find_if(
            contract.components.begin(), contract.components.end(),
            [&](const Component &candidate) {
                return candidate.id == prepared.component;
            });
        prepared.source = (pending / prepared.name).wstring();
        if (component != contract.components.end() && progress)
            progress({kiki::native::update_progress::Phase::Downloading,
                      prepared.name, 0, component->file.size});
        if (component == contract.components.end() ||
            !kiki::native::downloadVerifiedFile(
                component->file.url, prepared.source, component->file.size,
                component->file.sha256, error,
                [&](std::uint64_t downloadedBytes) {
                    if (progress)
                        progress({kiki::native::update_progress::Phase::Downloading,
                                  prepared.name, downloadedBytes,
                                  component->file.size});
                    return !state->updateCancelRequested.load();
                },
                [&]() {
                    if (progress)
                        progress({kiki::native::update_progress::Phase::VerifyingPayload,
                                  prepared.name});
                })) {
            removePendingDirectory(pending, updates);
            return false;
        }
    }
    std::wstring supportError;
    if (!state->updateCancelRequested.load() &&
        !native::pipeline::prepareSupport(journal, findVpxExecutable(state), envelope, includeVpxPackage, {}, supportError)) {
        if (error) *error = supportError;
        removePendingDirectory(pending, updates);
        return false;
    }
    if (state->updateCancelRequested.load()) {
        removePendingDirectory(pending, updates);
        return false;
    }
    if (progress)
        progress({kiki::native::update_progress::Phase::PreparingRestart,
                  {}, 0, 0});
    const fs::path helper = pending / L"KikiUpdateHelper.exe";
    const fs::path plan = pending / L"update.json";
    if (!CopyFileW(state->paths.executable.c_str(), helper.c_str(), TRUE)) {
        if (error)
            *error = L"Cannot create the temporary update helper: " +
                     kiki::native::windowsError(GetLastError());
        removePendingDirectory(pending, updates);
        return false;
    }
    if (!writeUpdateJournal(plan.wstring(), journal, error)) {
        removePendingDirectory(pending, updates);
        return false;
    }
    if (deferRestart) {
        if (summary) {
            summary->preparedHelper = helper.wstring();
            summary->preparedJournal = plan.wstring();
        }
    } else if (!startUpdateHelper(helper.wstring(), plan.wstring(),
                                  GetCurrentProcessId(),
                                  state->paths.applicationDirectory, error)) {
        removePendingDirectory(pending, updates);
        return false;
    }
    recordAcceptedRelease();
    if (message)
        *message = L"Verified and staged Kiki " +
            kiki::native::wide(contract.releaseVersion) + L" (" +
            std::to_wstring(journal.files.size()) +
            (deferRestart
                 ? L" component(s)). The download is ready. Restart Kiki to install it transactionally.\r\n"
                 : L" component(s)). Kiki will close, install transactionally, and reopen.\r\n");
    return true;
}

}  // namespace kiki::gadget_app
