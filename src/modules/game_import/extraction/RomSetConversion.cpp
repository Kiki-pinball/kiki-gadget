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
    if (!rom_set::installationName(report.identity.titleDirectory, report.identity.gameId,
                                  report.identity.version, &name)) return {};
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
    const auto old = inspect::inspectRoot(root, inspect::InspectionDepth::Identity);
    if (old.kind == "rom_set" || old.runtime.platform != "spike2" ||
        old.identity.gameId.empty() || old.identity.version.empty())
        return fail(L"Select an identified extracted Spike 2 installation to convert.");
    Result expected;
    expected.gameId = old.identity.gameId;
    expected.version = old.identity.version;
    expected.gameDirectory = old.identity.titleDirectory;
    const fs::path parent = fs::path(root).parent_path();
    // The card reader checks the original installation's game and version
    // before opening its writer. The writer publishes one completed ZIP.
    return installFromImage(image, parent.wstring(), result, error, progress, nullptr, &expected);
}

}  // namespace kiki::native::rom_set_install
