#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "WorkbenchDetail.h"
#include "modules/vpx/companion_files/DisplayLayout.h"

#include "modules/game_import/relink/Relink.h"
#include "modules/game_library/stern/SternReleaseCatalog.h"
#include "../../../core/SignedUpdateContract.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <tuple>

namespace fs = std::filesystem;

namespace kiki::native::workbench {

using namespace detail;

bool snapshotFile(const PortablePaths &paths, const std::wstring &source,
                  const std::wstring &operation, Snapshot *snapshot,
                  std::wstring *error) {
    if (!snapshot || !regularFile(source)) {
        setError(error, L"The file selected for snapshot does not exist.");
        return false;
    }
    Snapshot prepared;
    prepared.source = source;
    prepared.operation = operation;
    prepared.directory = uniqueBackupDirectory(paths, operation);
    if (!ensureDirectory(prepared.directory, error)) return false;
    prepared.storedFile = joinPath(prepared.directory, baseName(source));
    if (!CopyFileW(source.c_str(), prepared.storedFile.c_str(), TRUE)) {
        setError(error, L"Cannot create the recoverable snapshot: " +
                            windowsError(GetLastError()));
        return false;
    }
    if (!update::sha256File(source, &prepared.originalSha256, error)) return false;
    prepared.manifest = joinPath(prepared.directory, L"snapshot.json");
    if (!writeSnapshotManifest(prepared, error)) return false;
    *snapshot = std::move(prepared);
    if (error) error->clear();
    return true;
}

bool repairTableSidecar(const std::wstring &sidecar,
                        std::wstring *error, const std::wstring &vpxExecutable) {
    if (!regularFile(sidecar)) {
        setError(error, L"The table sidecar does not exist.");
        return false;
    }
    const std::wstring rollback = sidecar + L".kiki-old-" +
        std::to_wstring(GetCurrentProcessId());
    DeleteFileW(rollback.c_str());
    if (!CopyFileW(sidecar.c_str(), rollback.c_str(), TRUE)) {
        setError(error, L"Cannot prepare the table sidecar repair: " +
                            windowsError(GetLastError()));
        return false;
    }
    const std::array<std::tuple<const wchar_t *, const wchar_t *, const wchar_t *>, 4>
        entries{{
            {L"Plugin.Kiki", L"Enable", L"1"},
            {L"Plugin.Kiki", L"Control", L"1"},
            {companion_files::layoutFormat(vpxExecutable) == companion_files::LayoutFormat::Nixie
                ? L"Plugin.Nixie" : L"Plugin.ScoreView", L"Enable", L"1"},
            {L"ScoreView", L"ScoreViewOutput", L"1"}}};
    for (const auto &[section, key, value] : entries) {
        if (!WritePrivateProfileStringW(section, key, value, sidecar.c_str())) {
            const DWORD failure = GetLastError();
            MoveFileExW(rollback.c_str(), sidecar.c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
            setError(error, L"Cannot repair the table sidecar: " +
                                windowsError(failure));
            return false;
        }
    }
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, sidecar.c_str());
    if (!DeleteFileW(rollback.c_str())) {
        setError(error,
                 L"The sidecar was repaired, but its temporary rollback file could not be removed: " +
                     windowsError(GetLastError()));
        return false;
    }
    if (error) error->clear();
    return true;
}

bool restoreSnapshot(const Snapshot &snapshot, const std::wstring &destination,
                     std::wstring *error) {
    if (!regularFile(snapshot.storedFile) || snapshot.originalSha256.size() != 64) {
        setError(error, L"The selected workspace snapshot is incomplete.");
        return false;
    }
    std::string storedHash;
    if (!update::sha256File(snapshot.storedFile, &storedHash, error) ||
        storedHash != snapshot.originalSha256) {
        if (error && error->empty())
            *error = L"The workspace snapshot no longer matches its manifest.";
        return false;
    }
    const std::wstring temporary = destination + L".kiki-restore-" +
                                   std::to_wstring(GetCurrentProcessId());
    DeleteFileW(temporary.c_str());
    if (!CopyFileW(snapshot.storedFile.c_str(), temporary.c_str(), TRUE)) {
        setError(error, L"Cannot prepare the restored file: " +
                            windowsError(GetLastError()));
        return false;
    }
    if (MoveFileExW(temporary.c_str(), destination.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    const DWORD failure = GetLastError();
    DeleteFileW(temporary.c_str());
    setError(error, L"Cannot restore the snapshot: " + windowsError(failure));
    return false;
}


}  // namespace kiki::native::workbench
