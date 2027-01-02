#pragma once

#include "platform/windows/DpiScaling.h"
#include "platform/windows/style/SetupMark.h"
#include "modules/game_import/game_download/GameDownloadCommands.h"
#include <optional>

namespace kiki::gadget_app {
inline constexpr int kAddArchive = 6101;
inline constexpr int kAddExistingTable = 6103;
inline constexpr int kAddSearchVps = 6105;

namespace add_game_sources {
using native::ui_style::setup::Mark;

// Creation order also determines the keyboard tab order.
struct SourceButton {
    int id;
    const wchar_t *text;
    int x, y, width, height;
    std::optional<Mark> mark;
};
inline constexpr int width = 540, margin = 24;
inline constexpr int full = width - 2*margin, gap = 12;
inline constexpr int rowHeight = 68;
inline constexpr int groupHeight = 2*rowHeight + gap;
inline constexpr int gamesTop = 116, tablesTop = gamesTop + groupHeight + 60;
inline constexpr int height = tablesTop + groupHeight + margin;
inline constexpr SourceButton buttons[] = {
    {kAddGameDownload, L"Download and install from manufacturer\nGet official game software and updates",
        margin, gamesTop, full, rowHeight, Mark::Download},
    {kAddArchive, L"Install from a file\nInstall a ROM set, SD image, game package or table ZIP",
        margin, gamesTop + rowHeight + gap, full, rowHeight, Mark::Archive},
    {kAddSearchVps, L"Search VPS\nFind and download a VPX table",
        margin, tablesTop, full, rowHeight, Mark::Search},
    {kAddExistingTable, L"Add an existing table\nChoose the folder with your .vpx file to launch it in VPX",
        margin, tablesTop + rowHeight + gap, full, rowHeight, Mark::Folder},
    {IDCANCEL, L"\u00d7", width - margin - 42, 18, 42, 36, std::nullopt},
};
inline constexpr int primary = buttons[0].id;
inline constexpr const SourceButton *findButton(int id) {
    for (const auto &button : buttons)
        if (button.id == id) return &button;
    return nullptr;
}

inline void layout(HWND window, UINT dpi) {
    for (const auto &button : buttons)
        native::dpi_scaling::place(GetDlgItem(window, button.id), dpi,
            {button.x, button.y, button.width, button.height});
}

inline void create(HWND window, HFONT font) {
    for (const auto &button : buttons) {
        HWND control = CreateWindowExW(0, L"BUTTON", button.text,
            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | WS_TABSTOP,
            0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(button.id)),
            GetModuleHandleW(nullptr), nullptr);
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    }
    layout(window, GetDpiForWindow(window));
}
} // namespace add_game_sources
} // namespace kiki::gadget_app
