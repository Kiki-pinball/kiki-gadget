#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "platform/windows/PortableEnvironment.h"

#include <functional>
#include <string>

/* The Backglass tool: finds directB2S backglasses for the selected Stern
 * game in the Virtual Pinball Spreadsheet, downloads one through a signed-in
 * VPUniverse session or installs a file the user already has, and turns on
 * VPX's B2S plugin for the table. One window exists at a time; showing it
 * for another game retargets the open window. */
namespace kiki::native::vps_feedback { struct Release; }

namespace kiki::native::backglass {

/* Which media the window browses and installs for the selected game.
 * Topper mode reuses the whole Backglass tool: the same window shows the
 * spreadsheet's topperFiles rows plus the Kiki Drive "_Topper" library
 * (mirroring "_Backglass" translites), and installs `<stem>.topper.<ext>`
 * videos or `<stem>.topper-image.<ext>` images instead of a .directb2s.
 * Rom mode is the same tool for an ordinary VPX table's PinMAME ROM: the
 * spreadsheet's romFiles rows for the set the script requires, downloaded
 * through the same signed-in forum sessions (or opened in the browser) and
 * installed as `<table folder>\pinmame\roms\<set>.zip`. It has no Kiki
 * Drive library. */
enum class MediaKind { Backglass, Topper, Rom };

struct BackglassContext {
    MediaKind kind = MediaKind::Backglass;
    std::wstring tablePath;        // the .vpx the backglass belongs beside
    bool folderNamedCompanions = false;
    /* Rom mode: the PinMAME set the table's script requires ("ts_lx5").
     * It names the exact spreadsheet rows to list and the one ZIP the
     * window will install; nothing under another name is ever installed. */
    std::wstring romName;
    std::wstring requestedRomName; // Script identity before one-level alias resolution.
    std::wstring gameDisplayName;  // shown in the header
    /* The lowercase Kiki game id, "sword_of_rage_le". Keys the Kiki
     * translite and topper libraries, whose files are named by game
     * family. Empty when the selected game is unidentified, which lists
     * nothing from those libraries: an unidentified game owns no Kiki art,
     * and "Show all Kiki artwork" in Backglass reaches the whole folder. */
    std::wstring gameId;
    std::wstring sternTitle;       // catalog title used for matching
    std::wstring edition;          // "LE", "Premium", "Pro", or empty
    int year = 0;                  // catalog year, 0 when unknown
    std::wstring launchpadPalette = L"purple";
    /* Optional: lets the window remember its placement between runs. */
    const PortablePaths *paths = nullptr;
    SessionLog *log = nullptr;  // app-owned; outlives the window and its workers
    /* Receives one-line status text for the launchpad after an install or
     * removal. May be empty. */
    std::function<void(const std::wstring &)> reportStatus;
    /* Topper mode: opens the per-game topper configuration (which source
     * the Topper window shows at launch). App-provided; the window hides
     * its configuration button when absent. */
    std::function<void()> openTopperSettings;
    /* The game's Kiki topper row can be enabled when offerKikiTopper is
     * set. kikiPromptBlocked explains a prerequisite such as ROM setup.
     * Activation saves the per-game choice and enables VPX's topper window. */
    bool offerKikiTopper = false;
    bool kikiLedTopper = false;
    std::wstring kikiPromptBlocked;
    std::function<void()> onKikiTopperActivated;
    /* Active Kiki presentation at open, for callers without a live query. */
    bool kikiTopperActive = false;
    /* Makes an installed download take over: releases an explicit Kiki
     * choice back to automatic. Also called after a video installs, so a
     * fresh download never stays invisibly outranked. */
    std::function<void(bool image)> onSwitchToDownloads;
    /* The topper toggle: off records the per-game off choice (disconnect
     * only; installed media is never deleted by the window), on releases
     * it back to automatic and makes sure VPX's topper window is enabled.
     * Neither touches runtime settings — only the explicit Kiki-topper
     * activation does that. */
    std::function<void()> onTopperOff;
    std::function<void()> onTopperOn;
    /* Live answer to "does the next launch show a topper?", so the toggle
     * label and the offer track the state as it changes. */
    std::function<bool()> topperOnNow;
    /* Which source that is — L"video", L"image", L"kiki", or empty when off — for
     * the per-game manager's "Showing now" marking. */
    std::function<std::wstring()> activeTopperKind;
    /* The state at open, for callers without the live query. */
    bool topperOn = false;
    bool sharedAccess = false;
    std::function<void(HWND, const vps_feedback::Release *)> showFeedback;
};

void showBackglassWindow(HWND owner, HINSTANCE instance,
                         const BackglassContext &context);

/* Whether a Backglass window is currently open, for callers that keep
 * tool windows in sync with the selected game. */
bool backglassWindowVisible();
/* App shutdown must join workers before destroying their log and callbacks. */
void closeBackglassWindow();
/* Prevent concurrent session changes while the account manager is open.
 * Returns false if a sign-in or download is already in progress. */
bool pauseBackglassForAccountManagement(HWND *windowToResume);

}  // namespace kiki::native::backglass
