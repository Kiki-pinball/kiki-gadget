#include "KikiGadgetOperations.h"
#include "modules/game_import/extraction/RomSetInstallation.h"
#include "modules/game_import/images/CardSupport.h"
#include "modules/game_import/archive/rom_set/RomSet.h"
#include "modules/game_import/archive/rom_bundle/RomBundle.h"
#include "../modules/game_library/paths/NearbyFolder.h"

namespace kiki::gadget_app {

std::wstring addGameFolderName(const std::wstring &source) {
    std::wstring name = fs::path(source).stem().wstring();
    const std::wstring suffixes[] = {L".sdcard", L"-sdcard", L"_sdcard",
                                     L"-image", L"_image"};
    std::wstring lowered = name;
    std::transform(lowered.begin(), lowered.end(), lowered.begin(), towlower);
    for (const std::wstring &suffix : suffixes) {
        if (lowered.size() > suffix.size() &&
            lowered.compare(lowered.size() - suffix.size(), suffix.size(),
                            suffix) == 0) {
            name.resize(name.size() - suffix.size());
            break;
        }
    }
    for (wchar_t &character : name) {
        if (wcschr(L"<>:\"/\\|?*", character)) character = L'-';
    }
    while (!name.empty() && (name.back() == L' ' || name.back() == L'.'))
        name.pop_back();
    return name.empty() ? L"New Stern game" : name;
}

std::wstring importLandingLeaf(const std::wstring &source,
                               std::wstring *detectedName, bool *romSet, bool *spike2) {
    if (spike2) *spike2 = false;
    std::wstring detected = addGameFolderName(source);
    std::wstring landing =
        kiki::native::library_onboarding::safeImportLeafName(detected);
    if (romSet) *romSet = true;
    kiki::native::rom_set_install::Result set;
    if (kiki::native::rom_set_install::archiveSource(source, &set, nullptr)) {
        if (spike2) *spike2 = set.platform == "spike2";
        if (detectedName) {
            *detectedName = kiki::native::stern::displayNameForExactReleaseMatch(kiki::native::wide(set.gameId));
            if (detectedName->empty()) *detectedName = detected;
        }
        return kiki::native::wide(set.setName);
    }
    // Only independent native packages install into their own folder.
    // A card's filename or encryption never selects a different output.
    if (kiki::native::rom_bundle::isPackagePath(source)) {
        bool nativePackage = false;
        if (kiki::native::rom_bundle::inspectPackage(source, nullptr, &nativePackage) && nativePackage && romSet)
            *romSet = false;
        if (detectedName) *detectedName = detected;
        return landing;
    }
    // A compressed card's platform is confirmed by the installer, after reading its ELF.
    // This hint only chooses the suggested folder in the setup window.
    if (spike2) {
        auto name = fs::path(source).filename().wstring();
        std::transform(name.begin(), name.end(), name.begin(), towlower);
        const auto &format = native::card::additional;
        *spike2 = !native::card::hasFormat ||
            (name.find(format.label) == name.npos &&
             (format.filenameMarker.empty() || name.find(format.filenameMarker) == name.npos));
    }
    kiki::native::imagetools::ImageIdentity identity;
    if (kiki::native::imagetools::readImageIdentity(source, {}, &identity)) {
        const auto game = native::rom_set::spike2ProfileGame(identity.gameId, identity.gameId);
        std::string set;
        if (native::rom_set::installationName(identity.gameId, game, identity.version, &set))
            landing = native::wide(set);
        const auto catalogName = native::stern::displayNameForExactReleaseMatch(native::wide(game));
        if (!catalogName.empty()) detected = catalogName;
    }
    if (detectedName) *detectedName = detected;
    return landing;
}

bool chooseCompletelyBlankTableSource(
    AppState *state, std::wstring *blankTableSource) {
    if (!state || !blankTableSource) return false;
    std::wstring executable = findVpxExecutable(state);
    if (executable.empty()) {
        executable = choosePath(
            state->window, false, L"Locate VPinballX_BGFX64.exe",
            vpxExecutablePicker(kiki::native::nearby::folder(
                {executable,
                 kiki::native::directoryOf(
                     state->setupSelections.selectedTablesDirectory)})));
        if (executable.empty()) return false;
        if (!confirmVpxExecutableUsable(state, executable)) return false;
        std::wstring saveError;
        if (!rememberSelectedVpxExecutable(state, executable, &saveError)) {
            kiki::native::notice::show(state->window, saveError.c_str(),
                        L"VPX setting was not saved", MB_OK | MB_ICONERROR);
            return false;
        }
        if (vpxSupportReady(executable))
            adoptInstalledVpxRuntime(state, executable);
        refreshVpxStatus(state);
    }
    const std::wstring source = kiki::native::joinPath(
        kiki::native::joinPath(kiki::native::directoryOf(executable),
                               L"assets"),
        L"blankTable.vpx");
    if (!kiki::native::regularFile(source)) {
        kiki::native::notice::show(
            state->window,
            (L"Kiki could not find the Completely Blank Table template expected beside VPinballX_BGFX64.exe:\r\n\r\n" +
             source +
             L"\r\n\r\nChoose a complete VPX 10.9.0 installation before creating the table workspace.").c_str(),
            L"Completely Blank Table is missing",
            MB_OK | MB_ICONWARNING);
        return false;
    }
    *blankTableSource = source;
    return true;
}

}  // namespace kiki::gadget_app
