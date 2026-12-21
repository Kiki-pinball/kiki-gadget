#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "ChoiceDialog.h"
#include "ChoiceDialogLayout.h"
#include "../CustomWindowChrome.h"

namespace kiki::native::choice::detail {

inline constexpr wchar_t kWindowClass[] = L"KikiGadgetChoiceDialog";
inline constexpr int kFirstChoiceControl = 28100;
inline constexpr int kVerificationControl = 28099;
inline constexpr int kInstructionControl = 28098;
inline constexpr int kContentControl = 28097;
inline constexpr int kChoicesControl = 28096;
inline constexpr int kSearchControl = 28095;
inline constexpr int kCancelDetailControl = 28094;
// Sent to the dialog when the list's current row is the answer: Enter or
// Space on the list, Enter in the search box, or a click on a row.
inline constexpr UINT kActivateSelectionMessage = WM_APP + 1;

struct Context {
    const std::vector<Item> *items = nullptr;
    std::wstring instruction;
    std::wstring reviewSubtitle;
    std::optional<std::wstring> cancelDetail;
    std::wstring content;
    int defaultItemId = 0;
    int result = kDismissed;
    Verification *verification = nullptr;
    Geometry geometry;
    UINT dpi = 96;
    int selectedId = 0;
    bool filtering = false;
    bool verified = false;
    HFONT titleFont = nullptr;
    HFONT bodyFont = nullptr;
    HFONT detailFont = nullptr;
    HBRUSH background = nullptr;
    DialogTheme theme;
};

using dpi_scaling::pixels;
using custom_window_chrome::createScaledFont;
const Item *itemForControl(const Context *context, int controlId);
RECT monitorWorkArea(HWND window, const RECT *proposed = nullptr);
void measureGeometry(HWND window, Context &context, UINT dpi, const RECT &work);
void fillChoices(HWND window, Context &context);
void drawChoiceRow(const DRAWITEMSTRUCT *draw, const Context *context);
HWND initialFocus(HWND dialog, const Context &context);
void drawHeader(const DRAWITEMSTRUCT &draw, const Context &context);
void drawChoiceButton(const DRAWITEMSTRUCT *draw, const Context *context);
LRESULT CALLBACK procedure(HWND window, UINT message,
                           WPARAM wParam, LPARAM lParam);

}  // namespace kiki::native::choice::detail
