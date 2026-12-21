#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "DialogTheme.h"
#include "../style/SetupMark.h"

#include <optional>
#include <string>
#include <vector>

namespace kiki::native::choice {

struct Item {
    int id = 0;
    std::wstring title;
    std::wstring detail;
    bool requiresVerification = false;
    bool hideUnlessVerified = false;
    std::optional<ui_style::setup::Mark> mark = std::nullopt;
};

inline Item fileAction(int id, ui_style::setup::Mark mark, const wchar_t *title, const wchar_t *detail) {
    return {id, title, detail, false, false, mark};
}

// show() returns the selected Item::id, or kDismissed when the dialog was
// cancelled or could not be presented. Item ids must be non-zero, so the
// sentinel can never alias a real choice; Windows dialog codes such as
// IDCANCEL (2) are valid item ids.
inline constexpr int kDismissed = 0;

struct Verification {
    std::wstring label;
    bool checked = false;
    bool persistOnDismiss = false;
};

int show(HWND owner, const std::wstring &windowTitle,
         const std::wstring &instruction, const std::wstring &content,
         const std::vector<Item> &items, int defaultItemId,
         DialogTheme theme = {}, Verification *verification = nullptr);

// Full's confirmation prompts start on the footer, even if limited space
// turns the buttons into a list. Cancel and Escape both return kDismissed.
int showConfirmation(HWND owner, const std::wstring &windowTitle,
                     const std::wstring &instruction, const std::wstring &content,
                     const std::vector<Item> &actions, const std::wstring &cancelDetail,
                     DialogTheme theme);

int showFileChoices(HWND owner, const std::wstring &windowTitle, const std::wstring &instruction,
                    const std::wstring &subtitle, const std::wstring &content,
                    const std::vector<Item> &items, int defaultItemId,
                    DialogTheme theme, Verification *verification = nullptr);

}  // namespace kiki::native::choice
