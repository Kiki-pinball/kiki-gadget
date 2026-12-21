#pragma once

#include "../modules/game_library/workbench/Workbench.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

/* The per-game runtime override choices behind the Game startup settings
 * window, kept free of HWNDs so the summary text and combo rows can be
 * reasoned about without a window. */
namespace kiki::gadget_app {

inline constexpr std::array<kiki::native::workbench::RuntimeToggle, 4>
    kGameRuntimeOptions{
        kiki::native::workbench::RuntimeToggle::InsiderConnected,
        kiki::native::workbench::RuntimeToggle::Topper,
        kiki::native::workbench::RuntimeToggle::FactoryConfigInvalid,
        kiki::native::workbench::RuntimeToggle::QrReaderDisconnected};

const wchar_t *gameRuntimeOptionLabel(
    kiki::native::workbench::RuntimeToggle option);
/* Combo row for an override value: row 0 inherits the global setting, row 1
 * forces the option on, row 2 forces it off. Selections arrive as the
 * combo's LRESULT, kept as a plain integer so this header needs no
 * windows.h. */
int runtimeChoiceSelection(int overrideValue);
int runtimeOverrideFromChoice(std::intptr_t selection);
std::array<std::wstring, 3> gameRuntimeChoices(
    const kiki::native::workbench::Settings &settings,
    kiki::native::workbench::RuntimeToggle option);
bool effectiveGameRuntimeChoice(
    const kiki::native::workbench::Settings &settings,
    const kiki::native::workbench::RuntimeOverrides &overrides,
    kiki::native::workbench::RuntimeToggle option);
std::wstring gameRuntimeSummaryText(
    const kiki::native::workbench::Settings &settings,
    const kiki::native::workbench::RuntimeOverrides &choices);

/* Combo rows for the VPX Topper window's per-game content source: row 0 is
 * automatic, 1 the installed video, 2 the live-LED artwork, 3 off. The
 * availability flags only annotate the labels; an unavailable choice still
 * saves, because installing a video later should honor it. */
std::array<std::wstring, 4> topperSourceChoices(bool hasVideo,
                                                bool hasLedLayout);
int topperSourceSelection(std::wstring_view source);
std::wstring topperSourceFromChoice(std::intptr_t selection);

}  // namespace kiki::gadget_app
