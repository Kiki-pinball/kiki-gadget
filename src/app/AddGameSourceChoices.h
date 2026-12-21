#pragma once

#include "platform/windows/DpiScaling.h"
#include "modules/game_import/stern_download/SternDownloadCommands.h"

namespace kiki::gadget_app {
inline constexpr int kAddArchive = 6101;
inline constexpr int kAddExtraction = 6102;
inline constexpr int kAddExistingTable = 6103;
inline constexpr int kAddSearchVps = 6105;
inline constexpr int kAddTableSync = 6106;

namespace add_game_sources {
// Creation order also determines the keyboard tab order.
struct SourceButton {
    int id;
    const wchar_t *text;
    int x, y, width, height;
};
inline constexpr int width = 620, margin = 24, gap = 16;
inline constexpr int full = width - 2*margin, half = (full - gap)/2;
inline constexpr int second = margin + half + gap;
inline constexpr SourceButton buttons[] = {
    {kAddSternDownload, L"Download a game or update...\nBrowse available games and updates.", margin, 148, full, 76},
    {kAddExistingTable, L"Add existing table folder\nA VPX table folder you already have", margin, 238, half, 76},
    {kAddExtraction, L"Add existing ROM folder\nA game folder you already extracted", second, 238, half, 76},
    {kAddSearchVps, L"Search VPS\nFind and download a non-Kiki table", margin, 328, half, 76},
    {kAddTableSync, L"Sync table folders once\nReconnect a moved Tables folder", second, 328, half, 76},
    {kAddArchive, L"Install a ROM set or SD card image (Kiki / VPMU)\nVPMU SPIKE 2 ZIPs download 61 MiB if needed.", margin, 418, full, 76},
    {IDCANCEL, L"\u00d7", width - margin - 42, 18, 42, 36},
};
inline constexpr int primary = buttons[0].id;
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
