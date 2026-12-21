#pragma once

#include "BackglassWindow.h"

#include <string>

/* The ROM side of the Backglass tool: the same window listing the
 * spreadsheet's romFiles rows for the PinMAME set an ordinary VPX table's
 * script requires, downloading one through the shared forum sessions and
 * installing it beside the table. Pure wording is inline, like
 * TopperSource.h; the State branches live in RomSource.cpp. */
namespace kiki::native::backglass {

struct State;

/* "ts_lx5.zip": the one file name ROM mode will ever install. */
inline std::wstring romInstallFileName(const std::wstring &romName) {
    return romName + L".zip";
}

/* The window's explainer line: what the table needs and where it goes. */
inline std::wstring romGuideText(const std::wstring &romName) {
    return L"This table's script needs the PinMAME ROM set " +
           romInstallFileName(romName) +
           L". Pick a download below; Kiki installs only that exact set "
           L"(alone or inside a bundle) beside the table in pinmame\\roms.";
}

bool romMode(const State &state);
/* Rebuilds the installed-status line from the ZIP beside the table: ready,
 * present but unreadable, or missing. A present file, readable or not, is
 * what Remove ROM acts on. */
void refreshRomInstalledStatus(State &state);
/* Installs a downloaded or user-supplied ZIP as the required set. The
 * server or picked file name decides whether the ZIP is the set itself or
 * a bundle to take it from; an existing set is never replaced. */
void installRomSourceFile(State &state, const std::wstring &sourcePath,
                          const std::wstring &serverFileName,
                          bool deleteSourceAfter);
void removeInstalledRom(State &state);

}  // namespace kiki::native::backglass
