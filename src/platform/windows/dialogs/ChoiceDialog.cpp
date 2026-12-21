#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "platform/windows/style/Style.h"

#include "ChoiceDialog.h"
#include "ChoiceDialogDetail.h"
#include "OwnedDialog.h"
#include "../CustomWindowChrome.h"
#include <algorithm>

namespace kiki::native::choice {

HWND detail::initialFocus(HWND dialog, const Context &context) {
    if (context.cancelDetail) return GetDlgItem(dialog, IDCANCEL);
    if (context.geometry.list) return GetDlgItem(dialog, kChoicesControl);
    for (std::size_t i = 0; i < context.items->size(); ++i)
        if ((*context.items)[i].id == context.defaultItemId)
            return GetDlgItem(dialog, kFirstChoiceControl + static_cast<int>(i));
    return nullptr;
}

static int showImpl(HWND owner, const std::wstring &windowTitle,
         const std::wstring &instruction, const std::wstring &content,
         const std::vector<Item> &items, int defaultItemId,
         DialogTheme theme, Verification *verification, const std::wstring &reviewSubtitle,
         std::optional<std::wstring> cancelDetail = std::nullopt) {
    if (!owner || items.empty()) return kDismissed;
    for (std::size_t index = 0; index < items.size(); ++index) {
        if (!items[index].id || items[index].title.empty()) return kDismissed;
        for (std::size_t other = index + 1; other < items.size(); ++other)
            if (items[index].id == items[other].id) return kDismissed;
    }

    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = detail::procedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hbrBackground = nullptr;
    windowClass.lpszClassName = detail::kWindowClass;
    if (!RegisterClassExW(&windowClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return kDismissed;

    detail::Context context;
    context.items = &items;
    context.instruction = instruction;
    context.reviewSubtitle = reviewSubtitle;
    context.content = content;
    context.cancelDetail = std::move(cancelDetail);
    context.defaultItemId = defaultItemId;
    context.theme = theme;
    context.verification = verification;
    context.verified = verification && verification->checked;
    const UINT dpi = dpi_scaling::forWindow(owner);
    context.selectedId = defaultItemId;
    detail::measureGeometry(owner, context, dpi, detail::monitorWorkArea(owner));
    const int width = detail::pixels(dpi, context.geometry.width);
    const int height = detail::pixels(dpi, context.geometry.height);
    const POINT origin =
        custom_window_chrome::centeredOverOwner(owner, width, height);
    HWND dialog = CreateWindowExW(
        owned_dialog::kExtendedStyle, detail::kWindowClass,
        windowTitle.c_str(), owned_dialog::kStyle, origin.x, origin.y, width,
        height, owner, nullptr, instance, &context);
    if (!dialog) return kDismissed;
    owned_dialog::roundCorners(dialog, width, height,
                               detail::pixels(dpi, kiki::native::ui_style::window::dialogCorner),
                               &context.theme.primaryEdge);
    owned_dialog::runLoop(owner, dialog, detail::initialFocus(dialog, context));
    return context.result;
}

int show(HWND owner, const std::wstring &windowTitle,
         const std::wstring &instruction, const std::wstring &content,
         const std::vector<Item> &items, int defaultItemId,
         DialogTheme theme, Verification *verification) {
    return showImpl(owner, windowTitle, instruction, content, items, defaultItemId, theme, verification, {});
}

int showConfirmation(HWND owner, const std::wstring &windowTitle,
                     const std::wstring &instruction, const std::wstring &content,
                     const std::vector<Item> &actions, const std::wstring &cancelDetail,
                     DialogTheme theme) {
    return showImpl(owner, windowTitle, instruction, content, actions, kDismissed,
                    theme, nullptr, {}, cancelDetail);
}

int showFileChoices(HWND owner, const std::wstring &windowTitle, const std::wstring &instruction,
                    const std::wstring &subtitle, const std::wstring &content,
                    const std::vector<Item> &items, int defaultItemId,
                    DialogTheme theme, Verification *verification) {
    return showImpl(owner, windowTitle, instruction, content, items, defaultItemId, theme, verification, subtitle);
}

}  // namespace kiki::native::choice
