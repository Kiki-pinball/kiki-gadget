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

WorkspacePlan planWorkspace(const inspect::RootReport &root,
                            const std::wstring &tablesRoot,
                            const std::wstring &displayNameOverride,
                            const std::wstring &blankTableSource) {
    WorkspacePlan plan;
    plan.gameRoot = root.path;
    if (root.layoutStatus != "complete")
        plan.blockers.push_back(L"The selected game root is not complete and authenticated.");
    if (!directoryExists(tablesRoot))
        plan.blockers.push_back(L"Choose an existing Visual Pinball Tables directory.");
    if (root.identity.gameId.empty() || root.identity.version.empty())
        plan.blockers.push_back(L"The root does not expose a safe game/version identity.");
    if (!isVpxCompoundFile(blankTableSource))
        plan.blockers.push_back(
            L"The selected VPinballX_BGFX64.exe installation does not provide a usable assets\\blankTable.vpx template.");
    if (!plan.blockers.empty()) return plan;

    const std::wstring gameId = wide(root.identity.gameId);
    const std::wstring version = wide(root.identity.version);
    plan.displayName = displayNameOverride.empty()
        ? displayName(gameId)
        : stern::windowsSafeFolderName(displayNameOverride);
    plan.installationId = lower(gameId) + L"-" + version;
    plan.profileId = gameId;
    std::transform(plan.profileId.begin(), plan.profileId.end(),
                   plan.profileId.begin(),
                   [](wchar_t c) { return c == L' ' ? L'_' : std::towupper(c); });
    plan.profileId += L"/" + version;
    plan.tableDirectory = joinPath(tablesRoot, plan.displayName);
    plan.tableFile = joinPath(plan.tableDirectory, plan.displayName + L".vpx");
    plan.blankTableSource = blankTableSource;
    plan.tableIni = joinPath(plan.tableDirectory, plan.displayName + L".ini");
    plan.projectFile = joinPath(plan.tableDirectory, L"kiki-project.ini");
    plan.readmeFile = joinPath(plan.tableDirectory, L"KIKI-WORKSPACE.txt");
    plan.imageLink = joinPath(joinPath(joinPath(plan.tableDirectory, L"kiki"),
                                      L"images"), plan.installationId);
    plan.stateDirectory = joinPath(joinPath(joinPath(plan.tableDirectory, L"kiki"),
                                           L"states"), plan.installationId);
    plan.alreadyExists = directoryExists(plan.tableDirectory);
    if (plan.alreadyExists)
        plan.blockers.push_back(
            L"The proposed table workspace already exists; Kiki will not merge into it automatically.");
    for (const std::wstring &path : {plan.tableFile, plan.tableIni, plan.projectFile,
                                    plan.readmeFile, plan.imageLink})
        if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
            plan.blockers.push_back(L"Kiki will not overwrite existing workspace item: " + path);
    plan.changes = {
        L"Create table workspace " + plan.tableDirectory,
        L"Create completely blank VPX table " + plan.tableFile,
        L"Create sidecar " + plan.tableIni,
        L"Link the exact extracted root at " + plan.imageLink,
        L"Create writable state at " + plan.stateDirectory,
        L"Write project metadata and author checklist"};
    plan.ready = plan.blockers.empty();
    return plan;
}

bool createWorkspace(const PortablePaths &, const WorkspacePlan &plan,
                     std::wstring *error) {
    if (!plan.ready || plan.gameRoot.empty() ||
        !directoryExists(plan.gameRoot)) {
        setError(error, L"The workspace plan is not ready to apply.");
        return false;
    }
    const std::wstring staging = plan.tableDirectory + L".kiki-stage-" +
                                 std::to_wstring(GetCurrentProcessId());
    if (GetFileAttributesW(staging.c_str()) != INVALID_FILE_ATTRIBUTES) {
        setError(error, L"A previous workspace staging directory still exists: " +
                            staging);
        return false;
    }
    WorkspacePlan staged = plan;
    const auto stagePath = [&](const std::wstring &finalPath) {
        return staging + finalPath.substr(plan.tableDirectory.size());
    };
    staged.tableDirectory = staging;
    staged.tableFile = stagePath(plan.tableFile);
    staged.tableIni = stagePath(plan.tableIni);
    staged.projectFile = stagePath(plan.projectFile);
    staged.readmeFile = stagePath(plan.readmeFile);
    staged.imageLink = stagePath(plan.imageLink);
    staged.stateDirectory = stagePath(plan.stateDirectory);
    const auto cleanup = [&]() {
        RemoveDirectoryW(staged.imageLink.c_str());
        std::error_code ignored;
        fs::remove_all(fs::path(staging), ignored);
    };
    if (!ensureDirectory(staged.tableDirectory, error) ||
        !ensureDirectory(directoryOf(staged.imageLink), error) ||
        !ensureDirectory(staged.stateDirectory, error)) {
        cleanup();
        return false;
    }

    if (!CopyFileW(plan.blankTableSource.c_str(), staged.tableFile.c_str(), TRUE)) {
        const DWORD failure = GetLastError();
        cleanup();
        setError(error, L"Cannot create the completely blank VPX table: " +
                            windowsError(failure));
        return false;
    }

    std::ostringstream ini;
    ini << "[Plugin.Kiki]\r\nEnable = 1\r\nControl = 1\r\nGameId = pinmame::"
        << utf8(lower(plan.profileId.substr(0, plan.profileId.find(L'/'))))
        << "\r\nProfileId = " << utf8(plan.profileId)
        << "\r\n\r\n[" << companion_files::rendererSection(companion_files::layoutFormat(
            fs::path(plan.blankTableSource).parent_path().parent_path() / "VPinballX_BGFX64.exe"))
        << "]\r\nEnable = 1\r\n"
        << "\r\n[ScoreView]\r\nScoreViewOutput = 2\r\n";
    if (!writeNewFile(staged.tableIni, ini.str(), error)) {
        cleanup();
        return false;
    }

    std::ostringstream project;
    project << "[project]\r\nschema = kiki-table-workspace/v1\r\n"
            << "game_root = " << utf8(plan.gameRoot) << "\r\n"
            << "profile = " << utf8(plan.profileId) << "\r\n"
            << "installation = " << utf8(plan.installationId) << "\r\n";
    if (!writeNewFile(staged.projectFile, project.str(), error)) {
        cleanup();
        return false;
    }

    std::ostringstream readme;
    readme << "Kiki table workspace\r\n====================\r\n\r\n"
           << "Game profile: " << utf8(plan.profileId) << "\r\n"
           << "Exact game root: " << utf8(plan.gameRoot) << "\r\n\r\n"
           << "1. Start with " << utf8(baseName(staged.tableFile))
           << ", the same template as File > New > Completely Blank Table in VPinballX_BGFX64.exe.\r\n"
           << "2. Keep the generated " << utf8(baseName(staged.tableIni))
           << " beside it so VPX enables Kiki and its score display renderer.\r\n"
           << "3. Open the table in VPX or VPE for authoring and play.\r\n"
           << "4. Use Kiki Diagnostics > Test Boot only to validate the runtime.\r\n\r\n"
           << "Kiki does not modify the extracted game root or table binary.\r\n";
    if (!writeNewFile(staged.readmeFile, readme.str(), error)) {
        cleanup();
        return false;
    }

    if (!relink::createJunction(plan.gameRoot, staged.imageLink, error)) {
        cleanup();
        return false;
    }
    if (!MoveFileExW(staging.c_str(), plan.tableDirectory.c_str(),
                     MOVEFILE_WRITE_THROUGH)) {
        const DWORD failure = GetLastError();
        cleanup();
        setError(error, L"Cannot publish the prepared table workspace: " +
                            windowsError(failure));
        return false;
    }
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::workbench
