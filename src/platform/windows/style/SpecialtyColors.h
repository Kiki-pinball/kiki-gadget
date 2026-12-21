#pragma once

#include "SemanticColors.h"

// Distinctive visual roles complement the theme palettes. Keep screen-specific
// decoration values here, not in rendering or interaction code.
namespace kiki::native::ui_style {

namespace action {
inline constexpr COLORREF closePressed = RGB(104, 36, 76);
inline constexpr COLORREF setupReadyPressed = RGB(67, 132, 58);
inline constexpr COLORREF setupReady = RGB(88, 176, 75);
inline constexpr COLORREF setupMissingPressed = RGB(165, 38, 54);
inline constexpr COLORREF setupMissing = RGB(225, 47, 66);
inline constexpr COLORREF loginDisabled = RGB(52, 66, 96);
inline constexpr COLORREF loginPressed = RGB(46, 102, 196);
inline constexpr COLORREF login = RGB(66, 135, 245);
inline constexpr COLORREF onboardingPressed = RGB(25, 75, 33);
inline constexpr COLORREF onboarding = RGB(32, 96, 42);
inline constexpr COLORREF disabledPressed = RGB(65, 65, 69);
inline constexpr COLORREF disabled = RGB(77, 77, 82);
inline constexpr COLORREF updatePressed = RGB(91, 133, 54);
inline constexpr COLORREF update = RGB(112, 164, 64);
inline constexpr COLORREF swatchPurple = RGB(150, 72, 194);
inline constexpr COLORREF swatchGold = RGB(202, 154, 51);
inline constexpr COLORREF swatchTeal = RGB(57, 164, 157);
inline constexpr COLORREF disabledEdge = RGB(112, 112, 119);
inline constexpr COLORREF swatchEdge = RGB(83, 64, 91);
inline constexpr COLORREF readyEdge = RGB(189, 255, 178);
inline constexpr COLORREF missingEdge = RGB(255, 155, 168);
inline constexpr COLORREF loginDisabledEdge = RGB(84, 100, 132);
inline constexpr COLORREF loginEdge = RGB(176, 208, 255);
inline constexpr COLORREF loginDisabledText = RGB(150, 166, 196);
inline constexpr COLORREF disabledText = RGB(104, 99, 111);
}

namespace brand {
inline constexpr COLORREF setupAura = RGB(140, 255, 101);
inline constexpr COLORREF driveGreen = RGB(30, 163, 87);
inline constexpr COLORREF driveYellow = RGB(251, 188, 4);
inline constexpr COLORREF driveBlue = RGB(66, 133, 244);
}

namespace card {
inline constexpr COLORREF selectionText = RGB(185, 255, 128);
inline constexpr COLORREF selectionEdge = RGB(165, 255, 98);
inline constexpr COLORREF infoText = RGB(170, 214, 240);
inline constexpr COLORREF border = RGB(59, 51, 68);
inline constexpr COLORREF tableEdge = RGB(112, 76, 129);
inline constexpr COLORREF statusBackground = RGB(16, 15, 18);
inline constexpr COLORREF statusEdge = RGB(58, 54, 62);
inline constexpr COLORREF caught = RGB(182, 237, 90);
inline constexpr COLORREF libraryAccent = RGB(132, 83, 178);
inline constexpr COLORREF runtimeAccent = RGB(193, 50, 86);
inline constexpr COLORREF toolAccent = RGB(68, 161, 150);
}

namespace badge {
inline constexpr COLORREF kikiTable = RGB(118, 48, 158);
inline constexpr COLORREF vpxTable = RGB(12, 101, 159);
inline constexpr COLORREF unknownTable = RGB(82, 79, 88);
inline constexpr COLORREF readyFill = RGB(38, 140, 86);
inline constexpr COLORREF missingFill = RGB(190, 58, 68);
inline constexpr COLORREF attentionFill = RGB(222, 158, 34);
inline constexpr COLORREF attentionText = RGB(34, 24, 8);
inline constexpr COLORREF supportedFill = RGB(37, 104, 67);
inline constexpr COLORREF supportedEdge = RGB(87, 209, 133);
inline constexpr COLORREF supportedText = RGB(220, 255, 230);
inline constexpr COLORREF unsupportedFill = RGB(112, 38, 43);
inline constexpr COLORREF unsupportedEdge = RGB(245, 112, 119);
inline constexpr COLORREF unsupportedText = RGB(255, 230, 230);
}

namespace device {
inline constexpr COLORREF startPressed = RGB(135, 27, 54);
inline constexpr COLORREF start = RGB(220, 42, 78);
inline constexpr COLORREF startEdge = RGB(255, 125, 148);
inline constexpr COLORREF servicePressed = RGB(36, 139, 86);
inline constexpr COLORREF service = RGB(65, 232, 139);
inline constexpr COLORREF serviceEdge = RGB(165, 255, 203);
inline constexpr COLORREF serviceText = RGB(10, 42, 27);
inline constexpr COLORREF adjustPressed = RGB(11, 10, 13);
inline constexpr COLORREF adjust = RGB(27, 24, 31);
inline constexpr COLORREF adjustEdge = RGB(100, 91, 109);
inline constexpr COLORREF navigatePressed = RGB(56, 65, 75);
inline constexpr COLORREF navigate = RGB(91, 104, 117);
inline constexpr COLORREF navigateEdge = RGB(168, 183, 197);
inline constexpr COLORREF coinPressed = RGB(72, 39, 92);
inline constexpr COLORREF coin = RGB(111, 60, 139);
inline constexpr COLORREF coinEdge = RGB(207, 143, 237);
inline constexpr COLORREF chartThreshold = RGB(239, 108, 0);
inline constexpr COLORREF selected = RGB(60, 255, 179);
inline constexpr COLORREF switchMarker = RGB(77, 213, 255);
inline constexpr COLORREF motorMarker = RGB(255, 176, 72);
inline constexpr COLORREF deviceMarker = RGB(117, 235, 157);
inline constexpr COLORREF activeSwitch = RGB(246, 249, 244);
inline constexpr COLORREF activeSwitchText = RGB(35, 17, 41);
inline constexpr COLORREF activeText = RGB(18, 28, 22);
inline constexpr COLORREF activeHighlight = RGB(245, 255, 247);
inline constexpr COLORREF selectedRowText = RGB(24, 14, 28);
inline constexpr COLORREF selectedRow = RGB(247, 241, 250);
}

namespace trace {
inline constexpr COLORREF firmware = RGB(91, 225, 207);
inline constexpr COLORREF model = RGB(205, 162, 255);
}

} // namespace kiki::native::ui_style
