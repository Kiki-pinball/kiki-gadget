#include "OptionsWindowDetail.h"
#include "modules/launchpad/notes/InsiderNotice.h"
#include "modules/launchpad/notes/GameNotes.h"

namespace kiki::gadget_app::options {
namespace {
constexpr int kLaunchNotes = 8100, kInsider = 8101, kResetHidden = 8102, kNoteBase = 8110;
namespace notes = kiki::native::game_notes;
namespace policy = kiki::native::notifications;

void refresh(Context *c) {
    const auto &preferences = c->state->workbench.notifications;
    const auto panel = c->forms[notificationPage]->window;
    SendDlgItemMessageW(panel, kInsider, BM_SETCHECK, preferences.isHidden(policy::insiderKey) ? BST_UNCHECKED : BST_CHECKED, 0);
    SendDlgItemMessageW(panel, kLaunchNotes, BM_SETCHECK, preferences.launchNotes ? BST_CHECKED : BST_UNCHECKED, 0);
    for (size_t index = 0; index < notes::catalog().size(); ++index) {
        const auto id = kNoteBase + static_cast<int>(index);
        SendDlgItemMessageW(panel, id, BM_SETCHECK,
            preferences.isHidden(notes::notificationKey(notes::catalog()[index])) ? BST_UNCHECKED : BST_CHECKED, 0);
        EnableWindow(GetDlgItem(panel, id), preferences.launchNotes);
    }
}
}

void createNotificationOptions(Context *c, kiki::native::options_form::Form &f) {
    int y = 0;
    section(f, L"Launch notifications", y);
    const auto check = [&](int id, const std::wstring &label) {
        f.add(L"BUTTON", label, WS_TABSTOP | BS_AUTOCHECKBOX, id, 0, y, 0, 34, 18);
        y += 42;
    };
    check(kLaunchNotes, L"Show game notes when starting Run ROM or Run in VPX");
    f.add(L"STATIC", L"Notes close after six seconds. Click to dismiss a note or choose Don't show this again to hide it. "
        L"Update badges stay visible until you act on the update or dismiss it.",
        SS_LEFT | SS_NOPREFIX, kDescription, 0, y, 0, 50, 18);
    y += 54;
    section(f, L"Insider Connected", y);
    check(kInsider, L"Show the explanation when opening Insider Connected");
    section(f, L"Individual game notes", y);
    for (size_t index = 0; index < notes::catalog().size(); ++index)
        check(kNoteBase + static_cast<int>(index), notes::catalog()[index].title);
    y += 8;
    f.add(L"BUTTON", L"Restore hidden notifications", WS_TABSTOP | BS_OWNERDRAW,
        kResetHidden, 0, y, 245, 34);
    refresh(c);
}

bool notificationOptionsCommand(Context *c, WPARAM command, LPARAM source) {
    if (c->category != notificationPage || HIWORD(command) != BN_CLICKED || !source) return false;
    const int id = LOWORD(command);
    auto &preferences = c->state->workbench.notifications;
    const auto previous = preferences;
    const bool checked = SendMessageW(reinterpret_cast<HWND>(source), BM_GETCHECK, 0, 0) == BST_CHECKED;
    if (id == kLaunchNotes) preferences.launchNotes = checked;
    else if (id == kInsider) preferences.hide(policy::insiderKey, !checked);
    else if (id == kResetHidden) preferences.hidden.clear();
    else if (id >= kNoteBase && static_cast<size_t>(id - kNoteBase) < notes::catalog().size())
        preferences.hide(notes::notificationKey(notes::catalog()[id - kNoteBase]), !checked);
    else return false;
    std::wstring error;
    if (!kiki::native::workbench::saveSettings(c->state->paths, c->state->workbench, &error)) {
        preferences = previous;
        status(c, error);
    } else {
        c->state->notifications.clear();
        status(c, L"Notification preferences saved.");
    }
    refresh(c);
    return true;
}
} // namespace kiki::gadget_app::options
