#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <string>

/* "Manage toppers": the modal per-game view of everything topper-shaped
 * beside ONE table — the downloaded video, the installed Kiki topper
 * image, and the game's built-in live-LED Kiki topper — with the active
 * one marked and the Kiki rows standing out. Deleting acts on this
 * table's files only, right here in the dialog; choosing what to show or
 * installing a new file is handed back to the caller. */
namespace kiki::native::backglass::topper_manager {

struct DialogContext {
    std::wstring tablePath;   // the game's .vpx; the files live beside it
    std::wstring gameLabel;   // "Jaws LE" for titles and messages
    std::wstring palette;     // launchpad palette for theming
    bool kikiBuiltIn = false; // the game has a live-LED Kiki topper
    /* Why the Kiki topper cannot be chosen right now (for example, its
     * ROM is not set up); empty when it can. */
    std::wstring kikiBlocked;
    std::wstring activeKind;  // "video", "kiki", or empty for off
};

struct DialogResult {
    enum class Action {
        None,        // managed or cancelled; nothing for the caller
        UseVideo,    // show the installed video
        UseImage,    // show the installed static image
        UseKiki,     // activate the game's Kiki topper
        InstallFile, // install `path` for this table
    };
    Action action = Action::None;
    std::wstring path;
};

DialogResult show(HWND owner, HINSTANCE instance,
                  const DialogContext &context);

}  // namespace kiki::native::backglass::topper_manager
