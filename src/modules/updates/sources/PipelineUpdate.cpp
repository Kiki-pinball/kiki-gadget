#include "PipelineUpdate.h"
#include "WindowsApplication.h"
#include "RuntimeUpdates.h"
#include "modules/game_import/archive/zip/Zip.h"
#include "core/ProductEdition.h"
#include <windows.h>

namespace kiki::native::pipeline {
bool usePipelineUpdates(const std::wstring &signedFeed) {
    return (signedFeed.empty() || runtime_updates::isPublicFeed(signedFeed)) && releaseChecksEnabled();
}

bool saveBuildCopy(const fs::path &file, const fs::path &target, const std::string &sha256,
                   fs::path &saved, std::wstring &error) {
    saved.clear();
    error = L"Could not verify the downloaded Gadget build.";
    if (!hex(sha256, 64) || hash(file) != sha256) return false;
    error = L"Cannot save this build to Downloads. Check the folder permissions and free space.";
    for (unsigned n = 0; n < 1000; ++n) {
        const auto path = n ? target.parent_path() /
            (target.stem().wstring() + L" (" + std::to_wstring(n) + L")" + target.extension().wstring()) : target;
        if (!MoveFileW(file.c_str(), path.c_str())) {
            const auto reason = GetLastError();
            if (reason != ERROR_FILE_EXISTS && reason != ERROR_ALREADY_EXISTS &&
                GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
            if (hash(path) != sha256) continue;
        }
        saved = path;
        error.clear();
        return true;
    }
    error = L"Could not find an unused Gadget filename in Downloads.";
    return false;
}

GadgetUpdate::~GadgetUpdate() {
    if (!pending.empty()) {
        std::error_code ignored;
        fs::remove_all(pending, ignored);
    }
}

bool GadgetUpdate::stage(const fs::path &archive, const Artifact &expected,
                         const fs::path &executable, const fs::path &dataRoot,
                         const std::wstring &id, std::wstring &error) {
    error = L"The downloaded Gadget build could not be verified.";
    std::error_code ec;
    if (!pending.empty() || !journal.files.empty() ||
        !expected.bytes || expected.bytes > limit || !hex(expected.sha, 64) ||
        fs::file_size(archive, ec) != expected.bytes || ec || hash(archive) != expected.sha ||
        !validGadgetArchive(archive) || !reserve(executable, dataRoot, id, error)) return false;
    // A numbered build archive names its executable kiki-gadget.exe.
    if (!zip::extractNamedMember(archive.wstring(), "kiki-gadget.exe", payload().wstring(), &error))
        return false;
    return record(executable, dataRoot, id, {}, error);
}

bool GadgetUpdate::stageExecutable(const fs::path &file, const std::string &sha256,
                                   const fs::path &executable, const fs::path &dataRoot,
                                   const std::wstring &id, std::wstring &error) {
    error = L"The new Gadget executable could not be verified.";
    std::error_code ec;
    if (!pending.empty() || !journal.files.empty() || !hex(sha256, 64) || !file.is_absolute() ||
        fs::file_size(file, ec) > limit || ec || hash(file) != sha256 ||
        !reserve(executable, dataRoot, id, error)) return false;
    if (!fs::copy_file(file, payload(), fs::copy_options::none, ec)) {
        error = L"Could not stage the new Gadget executable.";
        return false;
    }
    return record(executable, dataRoot, id, sha256, error);
}

fs::path GadgetUpdate::payload() const { return pending / kiki::product::edition.wideApplication; }

bool GadgetUpdate::reserve(const fs::path &executable, const fs::path &dataRoot,
                           const std::wstring &id, std::wstring &error) {
    if (!windows_app::applicationTarget(executable)) {
        error = L"Cannot identify the running Gadget executable. Start Gadget from its original download.";
        return false;
    }
    if (!dataRoot.is_absolute() || id.empty() ||
        id.find_first_not_of(L"0123456789-") != std::wstring::npos) return false;
    std::error_code ec;
    const auto folder = dataRoot / L"updates" / (L"pending-" + id);
    if (!fs::create_directory(folder, ec)) {
        error = L"Could not create a new Gadget update folder.";
        return false;
    }
    pending = folder;
    return true;
}

bool GadgetUpdate::record(const fs::path &executable, const fs::path &dataRoot,
                          const std::wstring &id, const std::string &expected, std::wstring &error) {
    const auto original = hash(executable);
    if (original.empty()) {
        error = L"Could not verify the installed Gadget executable.";
        return false;
    }
    const auto payload = this->payload();
    DWORD type = 0;
    if (!GetBinaryTypeW(payload.c_str(), &type) || type != SCS_64BIT_BINARY) {
        error = L"The new Gadget executable is not a 64-bit Windows application.";
        return false;
    }
    const auto replacement = hash(payload);
    if (replacement.empty() || replacement == original || (!expected.empty() && replacement != expected)) {
        error = replacement.empty() || replacement != original ? L"Could not verify the new Gadget executable."
                                                               : L"This Gadget build is already installed.";
        return false;
    }
    journal.applicationExecutable = executable.wstring();
    journal.pendingDirectory = pending.wstring();
    journal.backupDirectory = (dataRoot / L"backups" / (L"backup-" + id)).wstring();
    journal.files.push_back({"kiki-gadget", kiki::product::edition.wideApplication, payload.wstring(),
                             executable.wstring(), original, replacement});
    error.clear();
    return true;
}

bool GadgetUpdate::commit(std::wstring &helper, std::wstring &plan, std::wstring &error) {
    if (pending.empty() || journal.files.size() != 1) return false;
    const auto installer = pending / L"KikiUpdateHelper.exe";
    const auto path = (pending / L"update.json").wstring();
    std::error_code ec;
    if (!fs::copy_file(journal.applicationExecutable, installer, ec) ||
        hash(installer) != journal.files.front().installedSha256) {
        error = L"Could not prepare the Gadget restart helper.";
        return false;
    }
    if (!update::writeUpdateJournal(path, journal, &error) ||
        !update::preparedUpdateApplies(path, journal.applicationExecutable, &error)) return false;
    helper = installer.wstring();
    plan = path;
    pending.clear();
    return true;
}
} // namespace kiki::native::pipeline
