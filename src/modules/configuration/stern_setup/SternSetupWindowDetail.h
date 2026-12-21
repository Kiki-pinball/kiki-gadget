#pragma once

#include "SternSetupWindow.h"
#include "modules/game_library/onboarding/LibraryOnboarding.h"
#include "modules/game_library/stern/SternReleaseCatalog.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "platform/windows/style/SurfaceStyle.h"

#include <windows.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::stern::detail {

inline constexpr wchar_t kWindowClass[] = L"KikiGadgetSternTableSetup";
inline constexpr wchar_t kTitle[] = L"Finish table setup";
inline constexpr int kDetected = 6301;
inline constexpr int kReleaseCombo = 6302;
inline constexpr int kFolderName = 6303;
inline constexpr int kDestinationPreview = 6304;
inline constexpr int kChangeLocation = 6305;
inline constexpr int kGameLabel = 6306;
inline constexpr int kFolderLabel = 6307;
inline constexpr int kDetectedLabel = 6308;
inline constexpr int kHint = 6309;
inline constexpr int kPreviewLabel = 6310;
inline constexpr int kReviewTableLabel = 6311;
inline constexpr int kReviewTable = 6312;
inline constexpr int kReviewNote = 6315;
inline constexpr int kReviewChoice = 6316;
inline constexpr int kPathFormat = 6317;
inline constexpr int kBodyTop = 88;
inline constexpr int kPreviewTop = 274;
inline constexpr int kRowHeight = 78;
inline constexpr int kReviewRowHeight = kRowHeight * 3 / 2;
inline constexpr int kPathInset = ui_style::surface_style::margin + 50;

struct Context {
    explicit Context(HWND owner)
        : owner(owner), brushes(tool_chrome::rememberedTheme(owner)),
          colors(ui_style::surface_style::colors(brushes.theme())) {}
    ~Context() { if (fieldFont) DeleteObject(fieldFont); }

    const HWND owner;
    const tool_chrome::ThemeBrushes brushes;
    const ui_style::surface_style::Colors colors;
    HFONT fieldFont = nullptr;
    std::wstring detectedName;
    std::wstring selectedFolderName;
    std::vector<ReleaseSearchResult> choices;
    SetupSource source = SetupSource::Archive;
    const Release *initialSelection = nullptr;
    const Release *selected = nullptr;
    bool rebuildingChoices = false;
    SetupDecision decision = SetupDecision::Cancel;
    bool offerDestination = false;
    std::wstring destinationParent;
    std::wstring selectedTableDirectory;
    std::wstring generatedTableDirectory;
    std::wstring landingLeaf, imagesParent;
    bool romSet = true;
    std::optional<library_onboarding::TableImportPlan> review;
    bool nativeConfirmation = false;
    bool fullPaths = false;
    std::wstring (*chooseTableDirectory)(HWND owner,
                                 const std::wstring &currentTableDirectory) = nullptr;

    const wchar_t *title() const { return review ? L"Confirm install location" : kTitle; }
};

std::wstring controlText(HWND control);
bool containsNonWhitespace(std::wstring_view value);

void updateUseThisNameButton(HWND window, Context *context);
void updateDestinationPreview(HWND window, Context *context);
void showSetupPage(HWND window, Context &context);
void updateSelectedReleaseAndGeneratedFolderName(HWND window, Context *context);
void replaceReleaseChoicesWithSearchResults(HWND window, Context *context);
bool handleCommand(HWND window, WPARAM wParam, Context *context);

HWND createSetupWindow(Context &context);
bool initializeControls(HWND window, Context *context);
void applyFieldFont(HWND window, Context &context);
void layoutControls(HWND window, const Context &context);
void drawReleaseSearchResult(HWND window, const Context &context,
                             const DRAWITEMSTRUCT &item);
void drawLabel(const Context &context, const DRAWITEMSTRUCT &item);
void drawAction(const Context &context, const DRAWITEMSTRUCT &item);
void paintWindow(HWND window, const Context &context, HDC dc, const RECT &client);

}  // namespace kiki::native::stern::detail
