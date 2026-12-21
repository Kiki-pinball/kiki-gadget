#pragma once

#include <windows.h>

#include <string>
#include <functional>

namespace kiki::native { struct TableEntry; }

namespace kiki::gadget_app {
struct AppState;

/* Width of the arrow part, and whether a screen point is on it. */
int vpxSplitArrowWidth(UINT dpi);
bool vpxSplitArrowHit(HWND button, POINT screen);

/* Paints the divider and the arrow into the button and narrows `label` to
 * what is left for the text. */
void paintVpxSplit(const DRAWITEMSTRUCT *item, COLORREF ink, RECT *label);

void showVpxRuntimeMenu(AppState *state, HWND button);
void launchSelectedTableDirectly(AppState *state);
bool prepareVpxSaveSnapshot(AppState *state, const kiki::native::TableEntry &table,
                            std::function<void()> afterVerified);
void finishVpxSaveSnapshot(AppState *state);

}  // namespace kiki::gadget_app
