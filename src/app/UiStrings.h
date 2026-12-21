#pragma once

// Equivalent actions share a label. Feature copy lives next to its related
// choices so changing a prompt also exposes the corresponding settings text.
namespace kiki::gadget_app::ui_text {
inline constexpr wchar_t runInVpx[] = L"Launch in VPX";
inline constexpr wchar_t editorLaunch[] = L"VPX editor";
inline constexpr wchar_t editorLaunchHelp[] =
    L"Open the table in the VPX editor instead of playing it directly. "
    L"Press F5 in VPX to play; the D debug window and the Live Editor are "
    L"only available this way. Unchecked, tables launch straight into play, "
    L"like a frontend.";
inline constexpr wchar_t selectVpxTable[] = L"Select .VPX Table";
inline constexpr wchar_t setUpRom[] = L"Set up ROM";
inline constexpr wchar_t logs[] = L"Logs...";
inline constexpr wchar_t tableFiles[] = L"Table folder files...";
inline constexpr wchar_t companionQuestion[] = L"Keep settings across table versions?";
inline constexpr wchar_t companionExplanation[] =
    L"VPX uses a shared file only when a table version has no file of its own.";
inline constexpr wchar_t shareCompanions[] = L"Share files across versions";
inline constexpr wchar_t shareCompanionsDetail[] = L"Use one set of files for versions in the same folder.";
inline constexpr wchar_t sharedIniOverrideTitle[] = L"Choose settings for this table";
inline constexpr wchar_t sharedIniOverrideExplanation[] =
    L"This table's INI currently takes priority over shared display settings.";
inline constexpr wchar_t separateCompanionsDetail[] = L"Give each version its own files and carry over available settings.";
inline constexpr wchar_t separateCompanions[] = L"Keep files separate";
inline constexpr wchar_t leaveCompanions[] = L"Leave files alone";
inline constexpr wchar_t rememberCompanions[] = L"Also use this choice as the default for other folders";
}  // namespace kiki::gadget_app::ui_text
