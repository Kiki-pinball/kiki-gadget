#pragma once

#include <windows.h>
#include <string>
#include <vector>

// Native replacements for the display tweaks cabinet owners script with
// third-party tools: rotating the playfield monitor (iRotate) and switching
// its DPI scale (SetDPI). Nothing here touches HWNDs, so the workspace UI can
// call it from any command handler.
namespace kiki::native::display {

struct Monitor {
    std::wstring deviceName;    // GDI name, e.g. \\.\DISPLAY1; key for rotation.
    std::wstring friendlyName;  // Monitor's EDID name, or the adapter when unknown.
    std::wstring monitorPath;   // Persistent monitor device interface, unlike DISPLAY1 numbering.
    bool primary = false;
    int orientationDegrees = 0;  // 0, 90, 180 or 270, clockwise.
    unsigned widthPixels = 0;    // Current mode as rotated.
    unsigned heightPixels = 0;
    // DPI scale in percent. Zero when the private scaling query failed for
    // this monitor; setScalePercent then reports an error instead of guessing.
    unsigned scalePercent = 0;
    unsigned recommendedPercent = 0;
    unsigned minimumPercent = 0;
    unsigned maximumPercent = 0;
    // Opaque scaling target: the display-config source this GDI display maps
    // to. Only setScalePercent interprets it.
    LUID adapterId{};
    UINT32 sourceId = 0;
    bool scalable = false;
};

// Lists every display attached to the desktop. Returns false only when
// Windows reports no display at all.
bool enumerateMonitors(std::vector<Monitor> *monitors, std::wstring *error);

// Rotates the display clockwise to 0, 90, 180 or 270 degrees and persists
// the choice in the registry. Succeeds without a mode switch when the display
// already has that orientation.
bool setOrientation(const std::wstring &deviceName, int degrees, std::wstring *error);

// Applies a Windows scale step (see kScalePercentSteps). Requests outside
// the monitor's range are clamped to its nearest limit; percents that are
// not a Windows step are rejected.
bool setScalePercent(const Monitor &monitor, unsigned percent, std::wstring *error);

}  // namespace kiki::native::display
