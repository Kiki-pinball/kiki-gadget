#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "RomSetConversion.h"
#include "../archive/rom_set/RomSet.h"
#include "../../game_library/inspection/RootInspection.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <filesystem>

namespace kiki::native::rom_set_install {
std::wstring existingConvertedSet(const std::wstring &root, const inspect::RootReport &report) {
    if (report.kind == "rom_set" || report.runtime.platform != "spike2" ||
        report.identity.gameId.empty() || report.identity.version.empty()) return {};
    std::string name;
    if (!rom_set::setNameForGame(report.identity.titleDirectory, report.identity.version, &name)) return {};
    const auto path = (std::filesystem::path(root).parent_path() / (wide(name) + L".zip")).wstring();
    const auto converted = inspect::inspectRoot(path);
    return converted.kind == "rom_set" && converted.layoutStatus == "complete" &&
        converted.identity.gameId == report.identity.gameId && converted.identity.version == report.identity.version
        ? path : std::wstring();
}

namespace fs = std::filesystem;

bool convertInstallation(const std::wstring &root, const std::wstring &image,
                         Result *result, std::wstring *error,
                         const extract::ProgressCallback &progress) {
    const auto fail = [&](const std::wstring &message) {
        if (error) *error = message;
        return false;
    };
    if (progress && !progress({0, L"Checking the existing game", root}))
        return fail(L"Conversion was cancelled.");
    const auto old = inspect::inspectRoot(root, inspect::InspectionDepth::Full);
    if (old.kind == "rom_set" || old.runtime.platform != "spike2" ||
        old.identity.gameId.empty() || old.identity.version.empty() ||
        old.runtime.gameSha256.empty())
        return fail(L"Select an identified extracted Spike 2 installation to convert.");
    for (const auto &issue : old.issues)
        if (issue.code.find("sidx") != std::string::npos || issue.code == "path_escapes_root")
            return fail(L"The existing game's identity could not be verified. Repair it before conversion.");
    Result expected;
    expected.gameId = old.identity.gameId;
    expected.version = old.identity.version;
    expected.gameDirectory = old.identity.titleDirectory;
    if (!rom_set::setNameForGame(expected.gameDirectory, expected.version, &expected.setName))
        return fail(L"This game does not have a supported ROM-set name.");
    const fs::path parent = fs::path(root).parent_path();
    const fs::path output = parent / (wide(expected.setName) + L".zip");
    std::error_code ec;
    if (fs::exists(output, ec))
        return fail(L"A ROM set already exists here. Select it from Choose ROM, or move it aside before converting: " + output.wstring());
    // A unique, exclusively created staging folder makes retries independent
    // of abandoned jobs. Its cleanup removes only the known files we created.
    const fs::path staging = parent / (L".kiki-conversion-" + std::to_wstring(GetCurrentProcessId()) +
                                      L"-" + std::to_wstring(GetTickCount64()));
    if (!CreateDirectoryW(staging.c_str(), nullptr)) return fail(L"Cannot create conversion staging beside the game.");
    struct Staging {
        fs::path directory;
        std::wstring set;
        ~Staging() {
            if (!set.empty()) DeleteFileW(set.c_str());
            RemoveDirectoryW(directory.c_str());
        }
    } cleanup{staging, {}};
    Result converted;
    if (!installFromImage(image, staging.wstring(), &converted, error,
            [&](const extract::Progress &p) {
                return !progress || progress({p.percent * 95 / 100, p.phase, p.currentFile});
            }, nullptr, &expected)) return false;
    cleanup.set = converted.setPath;
    const auto verified = inspect::inspectRoot(converted.setPath, inspect::InspectionDepth::Full);
    if (verified.layoutStatus != "complete")
        return fail(L"The rebuilt ROM set did not pass game identity verification. The original installation and saves are unchanged.");
    if (verified.runtime.gameSha256 != old.runtime.gameSha256)
        return fail(L"The SD-card executable differs from the installed game. Select its exact matching image. The old installation and saves are unchanged.");
    if (progress && !progress({99, L"Publishing the verified conversion", output.wstring()}))
        return fail(L"Conversion was cancelled.");
    if (!MoveFileExW(converted.setPath.c_str(), output.c_str(), MOVEFILE_WRITE_THROUGH))
        return fail(L"Cannot publish the conversion. The old installation and saves are unchanged.");
    cleanup.set.clear();
    converted.setPath = output.wstring();
    if (result) *result = converted;
    if (progress) progress({100, L"Conversion complete; original retained", output.wstring()});
    return true;
}

}  // namespace kiki::native::rom_set_install
