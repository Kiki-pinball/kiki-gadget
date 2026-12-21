#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "RomSource.h"

#include "BackglassWindowDetail.h"
#include "TopperSource.h"
#include "modules/vpx/table_script/PinMameRoms.h"
#include "platform/windows/dialogs/Notice.h"

#include <algorithm>

/* The ROM source: the same tool window browsing the spreadsheet's romFiles
 * instead of b2sFiles. Listing, sign-in and download are shared with the
 * backglass; what differs is here, mirroring TopperSource.cpp. */
namespace kiki::native::backglass {
namespace {

table_script::PinMameRom requiredRom(const State &state) {
    table_script::PinMameRom rom;
    rom.requirement = table_script::RomRequirement::Required;
    rom.name = utf8(state.context.requestedRomName.empty() ? state.context.romName : state.context.requestedRomName);
    return rom;
}

std::wstring romTarget(const State &state) {
    return pinmame_roms::requiredArchive(state.context.tablePath,
                                        requiredRom(state).name).wstring();
}

}  // namespace

bool romMode(const State &state) {
    return state.context.kind == MediaKind::Rom;
}

void refreshRomInstalledStatus(State &state) {
    const std::wstring target = romTarget(state);
    const bool present = !target.empty() && regularFile(target);
    const bool usable = present &&
        pinmame_roms::available(state.context.tablePath, requiredRom(state));
    state.installedPath = present ? target : std::wstring();
    std::wstring text;
    if (usable)
        text = L"Installed: " + displayPath(target);
    else if (present)
        text = displayPath(target) +
               L" is not a readable ROM ZIP. Remove it, then download again.";
    else if (state.context.tablePath.empty())
        text = L"No table selected.";
    else
        text = L"No ROM installed for this table; it needs " +
               romInstallFileName(state.context.romName) + L".";
    tool_chrome::setTextIfChanged(GetDlgItem(state.window, IdInstalledStatus),
                                  text.c_str());
    ShowWindow(GetDlgItem(state.window, IdShowFile), present ? SW_SHOW : SW_HIDE);
    state.refreshActions();
    state.fillOptions(true);
}

void installRomSourceFile(State &state, const std::wstring &sourcePath,
                          const std::wstring &serverFileName,
                          bool deleteSourceAfter) {
    InstallationGuard guard(state);
    std::wstring error;
    std::vector<std::string> placed;
    const bool installed = pinmame_roms::install(
        sourcePath, serverFileName, state.context.tablePath, &placed, &error);
    if (deleteSourceAfter) DeleteFileW(sourcePath.c_str());
    if (!installed) {
        state.setMessage(error);
        notice::show(state.window, error.c_str(), L"ROM was not installed",
                     MB_OK | MB_ICONERROR);
        return;
    }
    if (state.feedbackSource && !placed.empty()) {
        const auto required = std::find(placed.begin(), placed.end(), utf8(state.context.romName));
        const auto path = pinmame_roms::destination(state.context.tablePath,
            required != placed.end() ? *required : placed.front());
        state.saveFeedback(path.wstring(), state.feedbackSource->pageUrl);
    }
    state.refreshInstalledStatus();
    std::wstring names;
    for (const auto &rom : placed) {
        if (!names.empty()) names += L", ";
        names += wide(rom) + L".zip";
    }
    std::wstring summary =
        L"Installed " + names + L" beside the table in pinmame\\roms.";
    /* The installed set need not match the finder's guess; VPX decides at
     * launch which set the script actually loads. */
    if (std::find(placed.begin(), placed.end(),
                  utf8(state.context.romName)) == placed.end())
        summary += L" The table script decides which set VPX loads.";
    state.setMessage(summary);
    if (state.context.reportStatus) state.context.reportStatus(summary);
}

void removeInstalledRom(State &state) {
    if (state.downloading || state.signingIn || state.installedPath.empty()) return;
    InstallationGuard guard(state);
    const std::wstring question =
        L"Delete this ROM?\r\n\r\n" + displayPath(state.installedPath);
    if (notice::show(state.window, question.c_str(), L"Remove ROM",
                     MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    if (!DeleteFileW(state.installedPath.c_str())) {
        const std::wstring error = L"Cannot remove " +
            displayPath(state.installedPath) + L": " + windowsError(GetLastError());
        state.setMessage(error);
        notice::show(state.window, error.c_str(), L"ROM was not removed",
                     MB_OK | MB_ICONERROR);
        return;
    }
    state.refreshInstalledStatus();
    const std::wstring summary = L"Removed " +
        romInstallFileName(state.context.romName) + L" from " +
        (state.context.gameDisplayName.empty() ? L"this table"
                                               : state.context.gameDisplayName) +
        L".";
    state.setMessage(summary);
    if (state.context.reportStatus) state.context.reportStatus(summary);
}

}  // namespace kiki::native::backglass
