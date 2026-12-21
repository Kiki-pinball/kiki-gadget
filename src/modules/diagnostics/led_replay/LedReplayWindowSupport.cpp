#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "platform/windows/style/Style.h"

#include "LedReplayWindowDetail.h"

#include <kiki/kiki_runtime.h>
#include <commdlg.h>

#include <array>

namespace kiki::native::led_replay_window::detail {

int scaled(HWND window, int value) {
    return kiki::native::dpi_scaling::scaled(window, value);
}

std::wstring chooseLog(HWND owner, const std::wstring &initialDirectory) {
    std::array<wchar_t, 32768> path{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrFile = path.data();
    dialog.nMaxFile = static_cast<DWORD>(path.size());
    dialog.lpstrFilter =
        L"Kiki logs (*.log;*.txt)\0*.log;*.txt\0All files\0*.*\0\0";
    dialog.lpstrTitle = L"Select a Kiki LED replay log";
    dialog.lpstrInitialDir = initialDirectory.empty()
        ? nullptr : initialDirectory.c_str();
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    return GetOpenFileNameW(&dialog) ? path.data() : std::wstring();
}

std::wstring eventText(const led_replay::Event &event) {
    std::wstring text = event.kind == KIKI_LED_DECODE_EVENT_TOPPER_LETTER
        ? L"topper" : L"lamp";
    text += L" slot=" + std::to_wstring(event.slot) +
            L" index=" + std::to_wstring(event.index) +
            L" level=" + std::to_wstring(event.level);
    if (!event.letter.empty()) text += L" letter=" + event.letter;
    if (!event.source.empty()) text += L" source=" + event.source;
    return text;
}

}  // namespace kiki::native::led_replay_window::detail
