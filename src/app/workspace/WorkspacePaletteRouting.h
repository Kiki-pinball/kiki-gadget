#pragma once

#include "WorkspaceWindowIds.h"
#include "WorkspaceWindows.h"
#include "../UiStrings.h"
#include <array>

namespace kiki::native::workspace {

struct PaletteToolButton { int id; const wchar_t *label; };
inline constexpr std::array<PaletteToolButton, 13> kPaletteTools{{
    {IdPaletteRomControls, L"ROM Controls"},
    {IdPaletteSwitches, L"Switch Matrix"},
    {IdPaletteLayoutEditor, L"Playfield Tools"},
    {IdPaletteDevices, L"Device Inventory"},
    {IdPaletteCharts, L"Charts"},
    {IdPalettePerformance, L"Performance Monitor"},
    {IdPalettePlaytests, L"Playtests"},
    {IdPaletteGuestSystem, L"Guest System"},
    {IdPaletteInsiderConnected, L"Insider Connected"},
    {IdPaletteLogs, kiki::gadget_app::ui_text::logs},
    // Additional tools follow the core nine.
    /* The physical-topper diagnostic view. Distinct from the launchpad's
     * Topper media button, and only shown while a ROM session runs. */
    {IdPaletteTopper, L"Topper test"},
    /* The live expression-lighting view; only shown for a game whose layout
     * carries an expression surface (speaker rings, cabinet rails). */
    {IdPaletteExpression, L"Expression Lighting"},
    /* A title's second physical screen; only shown while the running ROM
     * publishes one. */
    {IdPaletteSecondScreen, L"Second Screen"},
}};

inline bool toolWindowForPaletteControl(int controlId, ToolWindow *window) {
    if (!window) return false;
    switch (controlId) {
        case IdPalettePerformance:
            *window = ToolWindow::Performance;
            return true;
        case IdPaletteSwitches:
            *window = ToolWindow::Switches;
            return true;
        case IdPaletteLights:
            *window = ToolWindow::Lights;
            return true;
        case IdPaletteTopper:
            *window = ToolWindow::Topper;
            return true;
        case IdPaletteDevices:
            *window = ToolWindow::Devices;
            return true;
        case IdPaletteMechanisms:
            *window = ToolWindow::Mechanisms;
            return true;
        case IdPaletteCharts:
            *window = ToolWindow::Charts;
            return true;
        case IdPalettePlaytests:
            *window = ToolWindow::Playtests;
            return true;
        case IdPaletteSecondScreen:
            *window = ToolWindow::SecondDisplay;
            return true;
        case IdPaletteGuestSystem:
            *window = ToolWindow::GuestSystem;
            return true;
        case IdPaletteInsiderConnected:
            *window = ToolWindow::InsiderConnected;
            return true;
        case IdPaletteLedReplay:
            *window = ToolWindow::LedReplay;
            return true;
        case IdPaletteExpression:
            *window = ToolWindow::Expression;
            return true;
        default:
            return false;
    }
}

}  // namespace kiki::native::workspace
