#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "../CustomWindowChrome.h"

/* What every dialog owned by another Kiki window shares: the window styles,
 * the frame messages that let a self-painted header drag the window, the
 * rounded borderless corners, and the modal message loop that parks the
 * owner until the dialog is gone. Placement comes from custom_window_chrome. */
namespace kiki::native::owned_dialog {

/* A dialog whose only job is a choice or a text entry keeps a fixed size
 * but can be dragged by its header and minimized. It gets its own taskbar
 * button because the owner is disabled while it shows, so that button is
 * the way back from a minimized dialog. It is never topmost: pinning is for
 * tool windows watched while a game runs, and a dialog that forced itself
 * above every other window could not be moved aside. */
inline constexpr DWORD kStyle = custom_window_chrome::kFixedSizeWindowStyle;
inline constexpr DWORD kExtendedStyle = WS_EX_APPWINDOW | WS_EX_CONTROLPARENT;

/* WM_NCCALCSIZE and WM_NCHITTEST for a dialog that paints its own header:
 * the whole window rectangle is client area, the top captionHeight pixels
 * drag the window, and nothing offers a resize edge. Returns true when the
 * message was handled and *result carries the answer. */
bool handleFrame(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam,
                 int captionHeight, LRESULT *result);

/* Clips a borderless popup to rounded corners and asks DWM for the same
 * rounding plus an optional accent border colour. */
void roundCorners(HWND dialog, int width, int height, int radius,
                  const COLORREF *borderColor);

/* Disables the owner, shows the dialog, optionally focuses one control,
 * pumps messages until the dialog is destroyed, and then gives the owner
 * back its input and foreground. A WM_QUIT seen while pumping is re-posted
 * so the application still exits. The owner is only re-enabled when this
 * call disabled it, so a prompt opened over an already disabled owner does
 * not wake it early. */
void runLoop(HWND owner, HWND dialog, HWND initialFocus);

}  // namespace kiki::native::owned_dialog
