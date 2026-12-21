#pragma once

#include <windows.h>

namespace kiki::native::workspace {

inline constexpr wchar_t kClassName[] = L"KikiIndependentWorkspaceWindow";
inline constexpr wchar_t kSwitchGridClassName[] = L"KikiSwitchLayoutGrid";
inline constexpr UINT_PTR kSwitchPulseTimer = 1;
inline constexpr UINT kSwitchPulseMilliseconds = 120;
inline constexpr UINT kSecondDisplayRotationCommand = 0x2B00;

enum class Kind {
    Rom, Palette, Switches, Lights, Topper, Devices, Mechanisms, Charts,
    Playtests, SecondDisplay,
    // Appended: the live expression-lighting surface (speaker rings, cabinet
    // rails). Kinds index the context array, so new kinds go last.
    Expression
};

enum ControlId {
    IdWindowClose = 5098,
    IdWindowPin = 5099,
    IdSwitch = 5100,
    IdTap,
    IdClose,
    IdOpen,
    IdStart,
    IdCoin,
    IdService,
    IdBack,
    IdMinus,
    IdPlus,
    IdLeft,
    IdRight,
    IdOwnership,
    IdSwitchList,
    IdSwitchStatus,
    IdSwitchView,
    IdSwitchPlayfield,
    IdToolPalette,
    IdReleaseAll,
    IdSwitchGrid,
    IdAction,
    IdSwitchBinding,
    IdPaletteSwitches = 5200,
    IdPaletteLights,
    IdPaletteTopper,
    IdPaletteDevices,
    IdPaletteMechanisms,
    IdPaletteCharts,
    IdRetiredPaletteAttach, // preserve subsequent command ids
    IdPaletteFps,
    IdPaletteClock,
    IdPalettePlaytests,
    IdPaletteGuestSystem,
    IdPaletteInsiderConnected,
    IdPaletteLedReplay,
    IdPaletteLogs,
    IdPaletteLaunchVpx,
    IdPaletteLayoutEditor,
    IdPlayfieldLayoutEditor,
    IdPlayfieldReload,
    IdPlayfieldBloom,
    IdTopperEnabled,
    IdTopperOverrideWarning,
    // Device Inventory views: All, then one per manual table in the order
    // Stern prints them (Driver, Switch, Light, Motor Reference). The view
    // index is the offset from IdDeviceAll.
    IdDeviceAll,
    IdDeviceDrivers,
    IdDeviceSwitches,
    IdDeviceLights,
    IdDeviceMotors,
    IdDeviceList,
    IdChartDevice,
    IdChartThreshold,
    IdChartDwellOn,
    IdChartDwellOff,
    IdChartWindow,
    IdPlaytestScenario,
    IdPlaytestAction,
    IdPlaytestRun,
    IdPlaytestRestartRun,
    IdPlaytestStop,
    IdPlaytestReload,
    IdPlaytestNew,
    IdPlaytestFolder,
    IdCheckpointName,
    IdCheckpointList,
    IdCheckpointSave,
    IdCheckpointRestore,
    IdCheckpointDrop,
    IdPlaytestDetail,
    IdPlaytestScenarioLabel,
    IdPlaytestActionLabel,
    IdPlaytestSwitches,
    IdPlaytestDevices,
    IdPlaytestScope,
    IdPlaytestScopeLabel,
    IdPlaytestDescription,
    IdPlaytestResultsLabel,
    IdPaletteGame = 5500,
    IdPaletteGameStatus,
    IdPaletteChooseGame,
    IdDeviceResetActivity,
    IdDeviceActivityStatus,
    // Appended so the ids above keep their values.
    IdPaletteSecondScreen,
    IdPaletteExpression,
    IdPalettePerformance,
    IdSwitchHistory,
    IdPaletteAutoOpen,
    IdPalettePause,
    IdPaletteStop,
    IdPaletteCollapse,
    IdPaletteRomControls,
};

}  // namespace kiki::native::workspace
