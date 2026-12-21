#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "platform/windows/style/SurfaceStyle.h"
#include "LiveLogWindowDetail.h"
#include "platform/windows/style/Style.h"

#include <filesystem>

#include <commdlg.h>
#include <algorithm>
#include <array>

namespace kiki::native::live_log {
namespace {

int scaled(HWND window, int value) {
    return kiki::native::dpi_scaling::scaled(window, value);
}

std::wstring chooseLog(HWND owner, const std::wstring &directory) {
    std::array<wchar_t, 32768> path{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = owner;
    dialog.lpstrFile = path.data();
    dialog.nMaxFile = static_cast<DWORD>(path.size());
    dialog.lpstrFilter =
        L"Log files (*.log;*.txt;*.jsonl)\0*.log;*.txt;*.jsonl\0All files\0*.*\0\0";
    dialog.lpstrTitle = L"Choose a log to view live";
    dialog.lpstrInitialDir = directory.empty() ? nullptr : directory.c_str();
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    return GetOpenFileNameW(&dialog) ? path.data() : std::wstring();
}

}  // namespace

Window::Impl::~Impl() {
    if (window) DestroyWindow(window);
    if (fixedFont) DeleteObject(fixedFont);
}

std::wstring Window::Impl::palette() const {
    return settings ? settings->launchpadPalette : L"purple";
}

void Window::Impl::applyTheme() {
    if (!window || !brushes.update(palette())) return;
    tool_chrome::applyFrame(window, brushes.theme());
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW |
                     RDW_NOERASE);
}

void Window::Impl::togglePinned() {
    if (!window) return;
    pinPreferenceExplicit = true;
    tool_chrome::setPinned(window, !tool_chrome::pinned(window));
    InvalidateRect(GetDlgItem(window, IdPin), nullptr, FALSE);
    savePlacement();
}

void Window::Impl::savePlacement() const {
    if (window && paths)
        tool_placement::save(window, *paths, kPlacementScope, kPlacementKey,
                             pinPreferenceExplicit);
}

void Window::Impl::setStatus(const std::wstring &text) const {
    tool_chrome::setTextIfChanged(GetDlgItem(window, IdStatus), text.c_str());
}

HWND Window::Impl::add(const wchar_t *className, const wchar_t *text,
                       DWORD style, int id) const {
    return tool_chrome::addChild(window, instance, className, text, style, id);
}

void Window::Impl::createControls() {
    add(L"BUTTON", L"Choose log", BS_PUSHBUTTON, IdChoose);
    add(L"BUTTON", L"Pause", BS_PUSHBUTTON, IdPause);
    add(L"BUTTON", L"Clear view", BS_PUSHBUTTON, IdClear);
    add(L"BUTTON", L"Pin window", BS_PUSHBUTTON, IdPin);
    add(L"BUTTON", L"Close window", BS_PUSHBUTTON, IdClose);
    add(L"STATIC", logPath.c_str(),
        SS_LEFT | SS_CENTERIMAGE | SS_PATHELLIPSIS, IdPath);
    HWND text = add(L"EDIT", L"",
        ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_BORDER |
            WS_VSCROLL | WS_HSCROLL | WS_TABSTOP,
        IdText);
    SendMessageW(text, EM_SETLIMITTEXT, 1024 * 1024, 0);
    createFixedFont();
    add(L"STATIC", L"Waiting for log changes.",
        SS_LEFT | SS_CENTERIMAGE, IdStatus);
}

void Window::Impl::createFixedFont() {
    HFONT previous = fixedFont;
    fixedFont = kiki::native::ui_style::createPixelFont(-scaled(window, kiki::native::ui_style::font::detailPixels), FW_NORMAL, kiki::native::ui_style::font::fixedFace);
    if (fixedFont)
        SendMessageW(GetDlgItem(window, IdText), WM_SETFONT,
                     reinterpret_cast<WPARAM>(fixedFont), TRUE);
    if (previous) DeleteObject(previous);
}

void Window::Impl::layout() const {
    RECT client{};
    GetClientRect(window, &client);
    const int margin = scaled(window, ui_style::surface_style::tool::margin);
    const int gap = scaled(window, 10);
    const int buttonHeight = scaled(window, 34);
    tool_chrome::layoutHeaderIcons(window, client, IdPin, IdClose);
    const int actionsTop = tool_chrome::headerHeight(window) + margin;
    const std::array<std::pair<int, int>, 3> left{{
        {IdChoose, 110}, {IdPause, 80}, {IdClear, 104}}};
    int x = margin;
    for (const auto &[id, width] : left) {
        MoveWindow(GetDlgItem(window, id), x, actionsTop,
                   scaled(window, width), buttonHeight, TRUE);
        x += scaled(window, width) + gap;
    }
    MoveWindow(GetDlgItem(window, IdPath), margin,
               actionsTop + buttonHeight + gap,
               client.right - 2 * margin, scaled(window, 30), TRUE);
    const int textTop = actionsTop + buttonHeight + gap + scaled(window, 36);
    const int statusHeight = scaled(window, 44);
    MoveWindow(GetDlgItem(window, IdText), margin, textTop,
               client.right - 2 * margin,
               std::max(scaled(window, 120), static_cast<int>(
                   client.bottom - textTop - margin - statusHeight)), TRUE);
    MoveWindow(GetDlgItem(window, IdStatus), margin,
               client.bottom - margin - statusHeight,
               client.right - 2 * margin, statusHeight, TRUE);
}

void Window::Impl::replaceText(const std::string &bytes) const {
    SetWindowTextW(GetDlgItem(window, IdText), wide(bytes).c_str());
    SendMessageW(GetDlgItem(window, IdText), EM_SETSEL, -1, -1);
    SendMessageW(GetDlgItem(window, IdText), EM_SCROLLCARET, 0, 0);
}

void Window::Impl::appendText(const std::string &bytes) const {
    if (bytes.empty()) return;
    HWND text = GetDlgItem(window, IdText);
    SendMessageW(text, EM_SETSEL, -1, -1);
    const std::wstring value = wide(bytes);
    SendMessageW(text, EM_REPLACESEL, FALSE,
                 reinterpret_cast<LPARAM>(value.c_str()));
    SendMessageW(text, EM_SCROLLCARET, 0, 0);
}

void Window::Impl::poll() {
    if (!window || paused || logPath.empty()) return;
    std::wstring error;
    const file_tail::Update update = reader.poll(logPath, &error);
    if (!error.empty()) {
        setStatus(error);
        return;
    }
    if (update.missing) {
        setStatus(L"Waiting for the selected log file to be created.");
        return;
    }
    if (!update.changed) return;
    if (update.reset) replaceText(update.appended);
    else appendText(update.appended);
    setStatus(L"Log updated. The viewer reads only when the file changes.");
}

void Window::Impl::choose() {
    const std::wstring selected = chooseLog(window, !logPath.empty()
        ? std::filesystem::path(logPath).parent_path().wstring()
        : paths ? paths->logDirectory : std::wstring());
    if (selected.empty()) return;
    logPath = selected;
    reader.reset();
    SetWindowTextW(GetDlgItem(window, IdText), L"");
    SetWindowTextW(GetDlgItem(window, IdPath), logPath.c_str());
    poll();
}

}  // namespace kiki::native::live_log
