#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "modules/workspace/shell/DialogChrome.h"
#include "IcPlayerWindowDetail.h"
#include "IcPlayerRuntimeOption.h"
#include "platform/windows/DpiScaling.h"
#include "platform/windows/style/Style.h"

#include "platform/windows/WindowRedrawBatch.h"
#include "modules/runtime/launch/RomLaunch.h"

#include <algorithm>


namespace ui_style = kiki::native::ui_style;

namespace kiki::native::ic_player_window {
namespace {

using tool_chrome::scaled;

}  // namespace

Window::Impl::~Impl() {
    cancelRecovery();
    if (window) DestroyWindow(window);
    if (fixedFont) DeleteObject(fixedFont);
    releasePreview();
    if (gdiplusToken) Gdiplus::GdiplusShutdown(gdiplusToken);
}

std::wstring Window::Impl::palette() const {
    return settings ? settings->launchpadPalette : L"purple";
}

bool Window::Impl::pinByDefault() const {
    return false;
}

void Window::Impl::applyTheme() {
    if (!window || !brushes.updateDialog(palette())) return;
    tool_chrome::applyFrame(window, brushes.theme());
    themed_list_box::apply(GetDlgItem(window, IdPlayers), brushes.theme());
    tool_chrome::applyComboTheme(GetDlgItem(window, IdAvatar),
                                 brushes.theme());
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW |
                     RDW_NOERASE);
}

HWND Window::Impl::add(const wchar_t *className, const wchar_t *text,
                       DWORD style, int id) const {
    if (!lstrcmpiW(className, L"BUTTON") && id != IdPin && id != IdClose)
        style |= WS_TABSTOP;
    return tool_chrome::addChild(window, instance, className, text, style, id);
}

void Window::Impl::setStatus(const std::wstring &text) const {
    if (window)
        tool_chrome::setTextIfChanged(GetDlgItem(window, IdStatus),
                                      text.c_str());
}

void Window::Impl::createControls() {
    add(L"BUTTON", L"Pin window", BS_PUSHBUTTON, IdPin);
    add(L"BUTTON", L"Close window", BS_PUSHBUTTON, IdClose);
    add(L"BUTTON", kRuntimeOptionLabel, BS_AUTOCHECKBOX, IdIcOnline);
    add(L"STATIC", L"Run ROM, the login key and the scanner use the active player. "
                   L"Logging in makes the selected player active.",
        SS_LEFT | SS_NOPREFIX, IdActivePlayerHint);
    add(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, IdRuntimeOverrideWarning);
    add(L"STATIC", L"No local players. Choose New player to create a profile.", SS_OWNERDRAW, IdEmpty);
    HWND players = add(
        L"LISTBOX", L"",
        LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS |
            LBS_NOINTEGRALHEIGHT | WS_TABSTOP,
        IdPlayers);
    SendMessageW(players, LB_SETITEMHEIGHT, 0, scaled(window, kPlayerRowHeight));
    themed_list_box::apply(players, brushes.theme());
    add(L"BUTTON", L"New player", BS_PUSHBUTTON, IdNew);
    add(L"BUTTON", L"Edit", BS_PUSHBUTTON, IdEdit);
    add(L"BUTTON", L"Remove", BS_PUSHBUTTON, IdRemove);
    add(L"BUTTON", L"Recover or import", BS_PUSHBUTTON, IdRecover);
    add(L"BUTTON", L"Network monitor", BS_PUSHBUTTON, IdMonitor);
    add(L"BUTTON", L"Set as active", BS_PUSHBUTTON, IdActivate);
    add(L"BUTTON", L"Log in", BS_PUSHBUTTON, IdLogIn);
    const auto addField = [this](std::size_t index) {
        add(L"STATIC", kFields[index].label, SS_LEFT | SS_CENTERIMAGE, fieldLabelId(index));
        add(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP |
            (kFields[index].editable ? 0 : ES_READONLY), fieldEditId(index));
    };
    // Keep tab order in visual order without changing the stored field keys.
    addField(0);
    addField(3);
    SendMessageW(GetDlgItem(window, fieldEditId(3)), EM_SETLIMITTEXT, 3, 0);
    add(L"STATIC", L"Avatar", SS_LEFT | SS_CENTERIMAGE, IdAvatarLabel);
    add(L"COMBOBOX", L"",
                      CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, IdAvatar);
    add(L"BUTTON", L"Download avatars", BS_PUSHBUTTON, IdDownloadAvatars);
    refreshGallery();
    tool_chrome::applyComboTheme(GetDlgItem(window, IdAvatar), brushes.theme());
    add(L"STATIC", L"Player color", SS_LEFT | SS_CENTERIMAGE, IdColorLabel);
    add(L"BUTTON", L"Choose color...", BS_PUSHBUTTON, IdColor);
    add(L"STATIC", L"", SS_OWNERDRAW, IdPreview);
    add(L"STATIC", L"Login details", SS_OWNERDRAW, IdLoginHeading);
    addField(1);
    addField(2);
    add(L"BUTTON", L"Regenerate identity", BS_PUSHBUTTON, IdRegenerate);
    add(L"STATIC", L"Login key", SS_LEFT | SS_CENTERIMAGE, IdHotkeyLabel);
    add(L"STATIC", L"Options > Keybindings", SS_LEFT | SS_CENTERIMAGE, IdHotkey);
    add(L"STATIC", L"Scanner port", SS_LEFT | SS_CENTERIMAGE,
        IdScannerLabel);
    add(L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, IdScanner);
    SendMessageW(GetDlgItem(window, IdScanner), EM_SETLIMITTEXT, 12, 0);
    add(L"STATIC", L"Back up both files before moving a profile. Keep the UUID, login code and game data filename unchanged.",
        SS_LEFT | SS_NOPREFIX, IdIdentitySafetyNotice);
    add(L"BUTTON", L"Open player file", BS_PUSHBUTTON, IdOpenPlayerFile);
    add(L"BUTTON", L"Open game data", BS_PUSHBUTTON, IdOpenGameData);
    add(L"BUTTON", L"Cancel", BS_PUSHBUTTON, IdCancel);
    add(L"BUTTON", L"Save player", BS_DEFPUSHBUTTON, IdSave);
    dialog_chrome::watchButtons(window);
    createFixedFont();
    add(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, IdStatus);
}

void Window::Impl::createFixedFont() {
    HFONT previous = fixedFont;
    fixedFont = ui_style::createPixelFont(-scaled(window, ui_style::font::detailPixels), FW_NORMAL, ui_style::font::fixedFace);
    /* Identifiers read better in a fixed-pitch face; the name stays in the
     * UI font. */
    if (fixedFont)
        for (std::size_t index = 0; index < kFields.size(); ++index)
            if (!kFields[index].editable)
                SendMessageW(GetDlgItem(window, fieldEditId(index)),
                             WM_SETFONT, reinterpret_cast<WPARAM>(fixedFont),
                             TRUE);
    if (previous) DeleteObject(previous);
}

void Window::Impl::layout() const {
    if (!window) return;
    RECT client{};
    GetClientRect(window, &client);
    const auto dpi = dpi_scaling::forWindow(window);
    const int w = dpi_scaling::logical(dpi, client.right);
    const int h = dpi_scaling::logical(dpi, client.bottom);
    const bool warning = GetWindowTextLengthW(GetDlgItem(window, IdRuntimeOverrideWarning)) != 0;
    const auto metrics = layoutMetrics(w, h, warning);
    constexpr int left = dialog_chrome::inset, gap = ui_style::space::medium;
    constexpr int top = dialog_chrome::headerHeight, button = dialog_chrome::actionHeight;
    const int right = w - left;
    const int width = right - left;
    const int actions = metrics.actions, status = metrics.status;
    const auto place = [this, dpi](int id, int x, int y, int width, int height) {
        dpi_scaling::place(GetDlgItem(window, id), dpi, {x, y, width, height}, true);
    };
    dialog_chrome::layoutCaption(window, {IdPin, IdClose});

    if (!addingPlayer && !editingPlayer) {
        const int profileActions = metrics.profileActions;
        place(IdIcOnline, left, top, width - 198 - gap, button);
        place(IdDownloadAvatars, right - 198, top, 198, button);
        place(IdActivePlayerHint, left, metrics.hintTop, width, metrics.hintHeight);
        place(IdRuntimeOverrideWarning, left, metrics.hintTop + metrics.hintHeight, width, warning ? 36 : 0);
        place(store.players().empty() ? IdEmpty : IdPlayers, left, metrics.listTop, width,
              std::max(1, metrics.listBottom - metrics.listTop));
        tool_chrome::roundChildWindow(GetDlgItem(window, IdPlayers), ui_style::field::corner);
        place(IdStatus, left, metrics.listBottom + gap, width, 40);
        int x = left;
        for (const auto &[id, size] : kLeftLandingActions) {
            place(id, x, profileActions, size, button);
            x += size + gap;
        }
        x = right;
        for (auto it = kRightLandingActions.rbegin(); it != kRightLandingActions.rend(); ++it) {
            x -= it->second;
            place(it->first, x, actions, it->second, button);
            x -= gap;
        }
        return;
    }

    place(IdStatus, left, status, width, actions - status - gap);
    // Pair the editable fields beside the live badge, as in Lite.
    const int row = metrics.profileRow, field = metrics.fieldHeight;
    const int end = right - metrics.previewSize - 2*gap;
    const int color = (metrics.singleRowPreview ? right : end) - colorWidth;
    const int initials = metrics.singleRowPreview ? end - 112 : color;
    const int label = row < 80 ? 22 : 26;
    place(fieldLabelId(0), left, top, initials - left - 12, label);
    place(fieldEditId(0), left, top + label, initials - left - 12, field);
    place(fieldLabelId(3), initials, top, end - initials, label);
    place(fieldEditId(3), initials, top + label, end - initials, field);
    place(IdAvatarLabel, left, top + row, metrics.avatarWidth, label);
    place(IdAvatar, left, top + row + label, metrics.avatarWidth, 300);
    place(IdDownloadAvatars, left + metrics.avatarWidth + avatarButtonGap,
          top + row + label, avatarButtonWidth, button);
    place(IdColorLabel, color, top + row, colorWidth, label);
    place(IdColor, color, top + row + label, colorWidth, button);
    const int previewHeight = metrics.singleRowPreview ? row : row*2;
    place(IdPreview, right - metrics.previewSize, top + (previewHeight - metrics.previewSize)/2,
          metrics.previewSize, metrics.previewSize);

    const int uuid = metrics.uuid, code = metrics.code;
    const int value = left + 104;
    place(IdLoginHeading, left, metrics.loginHeading, width, 26);
    place(fieldLabelId(1), left, uuid, value - left, field);
    place(fieldEditId(1), value, uuid, right - value, field);
    place(fieldLabelId(2), left, code, value - left, field);
    place(fieldEditId(2), value, code, right - value - (addingPlayer ? 178 + ui_style::space::large : 0), field);
    const int details = metrics.details;
    if (addingPlayer) {
        place(IdRegenerate, right - 178, code, 178, field);
        place(IdHotkeyLabel, left, details, value - left, field);
        place(IdHotkey, value, details, right - 228 - value, field);
        place(IdScannerLabel, right - 216, details, 104, field);
        place(IdScanner, right - 112, details, 112, field);
    } else {
        place(IdIdentitySafetyNotice, left, details, width, std::max(1, status - gap - details));
        place(IdOpenPlayerFile, left, actions, 132, button);
        place(IdOpenGameData, left + 132 + gap, actions, 136, button);
    }
    place(IdCancel, right - 138 - gap - 88, actions, 88, button);
    place(IdSave, right - 138, actions, 138, button);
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

void Window::Impl::loadRuntimeOptions() const {
    if (!window || !settings) return;
    const workbench::GameSelection *game =
        selectedGameProfileId
        ? workbench::findGameSelection(*settings, *selectedGameProfileId)
        : nullptr;
    const int overrideValue = game
        ? workbench::runtimeOverride(
              game->runtimeOverrides,
              workbench::RuntimeToggle::InsiderConnected)
        : -1;
    const auto warning = GetDlgItem(window, IdRuntimeOverrideWarning);
    const bool wasOverridden = GetWindowTextLengthW(warning) != 0;
    syncRuntimeOption(GetDlgItem(window, IdIcOnline), warning,
                      settings->insiderConnectedEnabled, overrideValue >= 0);
    if (wasOverridden != (overrideValue >= 0) && !addingPlayer && !editingPlayer)
        layoutWindowChildren(window, [this] { layout(); });
}

void Window::Impl::saveRuntimeOption() {
    if (!window || !settings || !paths) return;
    const bool enabled = SendMessageW(
        GetDlgItem(window, IdIcOnline), BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool previous = settings->insiderConnectedEnabled;
    settings->insiderConnectedEnabled = enabled;
    std::wstring error;
    if (!workbench::saveSettings(*paths, *settings, &error)) {
        settings->insiderConnectedEnabled = previous;
        loadRuntimeOptions();
        setStatus(L"Insider Connected choice was not saved: " + error);
        return;
    }
    if (launchSettings) {
        const workbench::GameSelection *game =
            selectedGameProfileId
            ? workbench::findGameSelection(*settings, *selectedGameProfileId)
            : nullptr;
        launchSettings->runtimeOptions =
            rom_launch::effectiveRuntimeOptions(*settings, game);
    }
    setStatus(std::wstring(L"Insider Connected ") +
              (enabled ? L"enabled" : L"disabled") +
              L" for the next game start.");
}

}  // namespace kiki::native::ic_player_window
