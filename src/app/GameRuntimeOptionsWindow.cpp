#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
// Operations first: it owns the UNICODE/windows.h setup the controls need.
#include "KikiGadgetOperations.h"
#include "GameRuntimeChoices.h"
#include "modules/game_import/archive/rom_set/RomSet.h"
#include "modules/launchpad/backglass/TopperInstall.h"
#include "modules/launchpad/artwork/DndTopperArtwork.h"
#include "modules/runtime/launch/RomLaunch.h"
#include "modules/workspace/shell/DialogChrome.h"
#include "modules/workspace/tooling/PlayfieldBundleResources.h"
#include "modules/workspace/tooling/TopperLayoutExport.h"

#include <kiki/kiki_rom_profiles.h>
#include <algorithm>
#include <filesystem>

namespace kiki::gadget_app {
namespace {

namespace tool_chrome = kiki::native::tool_chrome;

constexpr wchar_t kGameRuntimeOptionsClass[] =
    L"KikiGadgetGameRuntimeOptions";
constexpr int kFirstGameRuntimeOptionId = 7110;
constexpr int kFirstGameRuntimeLabelId = 7120;
constexpr int kGameRuntimeFeaturesHeadingId = 7130;
constexpr int kGameRuntimeDiagnosticsHeadingId = 7131;
constexpr int kGameRuntimeSummaryHeadingId = 7132;
constexpr int kGameRuntimeSummaryId = 7133;
constexpr int kGameRuntimeClose = 7134;
constexpr int kGameRuntimeTopperSourceId = 7135;
constexpr int kGameRuntimeTopperSourceLabelId = 7136;
constexpr int kGameRuntimeStartupMessagesId = 7137;
constexpr int kRomProfileId = 7138;
constexpr int kRomProfileLabelId = 7139;
constexpr int kRomProfileRow = 48;
constexpr int kGameRuntimeWidth = 720;
constexpr int kGameRuntimeHeight = 656;
constexpr tool_chrome::HeaderButtons kGameRuntimeButtons{
    0, kGameRuntimeClose, 0, IDOK};

struct GameRuntimeOptionsContext {
    AppState *state = nullptr;
    std::wstring title;
    kiki::native::workbench::RuntimeOverrides overrides;
    std::wstring topperSource;
    bool topperVideoAvailable = false;
    bool topperLedAvailable = false;
    bool showStartupMessages = true;
    std::filesystem::path rom;
    std::vector<std::wstring> profiles;
    std::wstring detected;
    int originalProfile = 0;
    tool_chrome::ThemeBrushes brushes;
};

bool isGameRuntimeOptionCombo(int id) {
    return id >= kFirstGameRuntimeOptionId &&
           id < kFirstGameRuntimeOptionId +
                    static_cast<int>(kGameRuntimeOptions.size());
}

bool isGameRuntimeHeading(int id) {
    return id == kGameRuntimeFeaturesHeadingId ||
           id == kGameRuntimeDiagnosticsHeadingId ||
           id == kGameRuntimeSummaryHeadingId;
}

kiki::native::workbench::RuntimeOverrides gameRuntimeChoicesFromWindow(
    HWND window, const GameRuntimeOptionsContext &context) {
    auto choices = context.overrides;
    for (std::size_t index = 0; index < kGameRuntimeOptions.size(); ++index) {
        const LRESULT selection = SendMessageW(
            GetDlgItem(window, kFirstGameRuntimeOptionId +
                                   static_cast<int>(index)),
            CB_GETCURSEL, 0, 0);
        kiki::native::workbench::setRuntimeOverride(
            &choices, kGameRuntimeOptions[index],
            runtimeOverrideFromChoice(selection));
    }
    return choices;
}

void refreshGameRuntimeSummary(HWND window,
                               const GameRuntimeOptionsContext *context) {
    if (!window || !context || !context->state) return;
    const auto text = gameRuntimeSummaryText(context->state->workbench,
                                              gameRuntimeChoicesFromWindow(window, *context));
    const HWND summary = GetDlgItem(window, kGameRuntimeSummaryId);
    if (tool_chrome::setTextIfChanged(summary, text.c_str()))
        InvalidateRect(summary, nullptr, FALSE);
}

void layoutGameRuntimeControls(HWND window) {
    const auto px = [window](int logical) { return tool_chrome::scaled(window, logical); };
    RECT client{};
    GetClientRect(window, &client);
    native::dialog_chrome::layoutCaption(window, {kGameRuntimeClose});
    constexpr int left = native::dialog_chrome::inset;
    const int right = native::dpi_scaling::logical(GetDpiForWindow(window), client.right) - left;
    const int width = right - left;
    const auto place = [&](int id, int x, int y, int w, int h) {
        MoveWindow(GetDlgItem(window, id), px(x), px(y), px(w), px(h), TRUE);
    };
    // Labels and controls use the same row centre. The native combo's height
    // argument includes the open list, not just the closed field.
    constexpr int field = 302;
    const auto row = [&](int label, int combo, int y) {
        place(label, left, y, field - left - 12, 38);
        place(combo, field, y, right - field, 208);
    };
    place(kGameRuntimeFeaturesHeadingId, left, 92, width, 30);
    place(kGameRuntimeDiagnosticsHeadingId, left, 318, width, 30);
    const int extra = GetDlgItem(window, kRomProfileId) ? kRomProfileRow : 0;
    if (extra) row(kRomProfileLabelId, kRomProfileId, 354);
    place(kGameRuntimeSummaryHeadingId, left, 462 + extra, width, 30);
    place(kGameRuntimeSummaryId, left, 498 + extra, width, 54);
    place(kGameRuntimeStartupMessagesId, left, 274, width, 32);
    row(kGameRuntimeTopperSourceLabelId, kGameRuntimeTopperSourceId, 228);
    for (std::size_t index = 0; index < kGameRuntimeOptions.size(); ++index) {
        const int i = static_cast<int>(index);
        row(kFirstGameRuntimeLabelId + i, kFirstGameRuntimeOptionId + i,
            (i < 2 ? 128 : 354 + extra) + (i % 2) * 50);
    }
    native::dialog_chrome::layoutActions(window, {{IDCANCEL, 100}, {IDOK, 128}});
}

void createGameRuntimeControls(HWND window,
                               GameRuntimeOptionsContext *context) {
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    AppState *state = context->state;
    tool_chrome::addChild(window, instance, L"BUTTON", L"Close", BS_PUSHBUTTON,
                          kGameRuntimeClose);
    const auto addStatic = [&](const wchar_t *text, int id) {
        return tool_chrome::addChild(
            window, instance, L"STATIC", text, SS_OWNERDRAW | SS_NOPREFIX, id);
    };
    addStatic(L"Game features", kGameRuntimeFeaturesHeadingId);
    addStatic(L"Testing and troubleshooting", kGameRuntimeDiagnosticsHeadingId);
    addStatic(L"This game will start with", kGameRuntimeSummaryHeadingId);
    addStatic(L"", kGameRuntimeSummaryId);
    HWND startupMessages = tool_chrome::addChild(
        window, instance, L"BUTTON", L"Show startup messages in Gadget and VPX",
        BS_AUTOCHECKBOX | WS_TABSTOP, kGameRuntimeStartupMessagesId);
    SendMessageW(startupMessages, BM_SETCHECK,
        context->showStartupMessages ? BST_CHECKED : BST_UNCHECKED, 0);
    addStatic(L"Topper window shows", kGameRuntimeTopperSourceLabelId);
    HWND topperCombo = tool_chrome::addChild(
        window, instance, L"COMBOBOX", L"",
        WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, kGameRuntimeTopperSourceId);
    for (const auto &text : topperSourceChoices(context->topperVideoAvailable,
                                                context->topperLedAvailable))
        SendMessageW(topperCombo, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(text.c_str()));
    SendMessageW(topperCombo, CB_SETCURSEL,
                 topperSourceSelection(context->topperSource), 0);
    tool_chrome::applyComboTheme(topperCombo, context->brushes.theme());
    for (std::size_t index = 0; index < kGameRuntimeOptions.size(); ++index) {
        const auto option = kGameRuntimeOptions[index];
        addStatic(gameRuntimeOptionLabel(option),
                  kFirstGameRuntimeLabelId + static_cast<int>(index));
        HWND choice = tool_chrome::addChild(
            window, instance, L"COMBOBOX", L"",
            WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
            kFirstGameRuntimeOptionId + static_cast<int>(index));
        for (const auto &text : gameRuntimeChoices(state->workbench, option))
            SendMessageW(choice, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(text.c_str()));
        SendMessageW(choice, CB_SETCURSEL,
                     runtimeChoiceSelection(
                         kiki::native::workbench::runtimeOverride(
                             context->overrides, option)),
                     0);
        tool_chrome::applyComboTheme(choice, context->brushes.theme());
    }
    if (!context->profiles.empty()) {
        addStatic(L"ROM profile", kRomProfileLabelId);
        HWND picker = tool_chrome::addChild(window, instance, L"COMBOBOX", L"",
            WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, kRomProfileId);
        const std::wstring automatic = context->detected.empty() ? L"Automatic"
            : L"Automatic (" + context->detected + L")";
        SendMessageW(picker, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(automatic.c_str()));
        for (const auto &id : context->profiles)
            SendMessageW(picker, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(id.c_str()));
        SendMessageW(picker, CB_SETCURSEL, context->originalProfile, 0);
        tool_chrome::applyComboTheme(picker, context->brushes.theme());
    }
    refreshGameRuntimeSummary(window, context);
    tool_chrome::addChild(window, instance, L"BUTTON", L"Cancel",
                          BS_PUSHBUTTON | WS_TABSTOP, IDCANCEL);
    tool_chrome::addChild(window, instance, L"BUTTON", L"Save", BS_DEFPUSHBUTTON | WS_TABSTOP, IDOK);
    native::dialog_chrome::watchButtons(window);
    layoutGameRuntimeControls(window);
}

void paintGameRuntimeOptions(HWND window, HDC device, const RECT &client,
                             const GameRuntimeOptionsContext *context) {
    const auto &theme = context->brushes.theme();
    native::dialog_chrome::paintHeader(window, device, client, theme,
                                       L"Game startup settings", context->title);
    const int margin = tool_chrome::scaled(window, native::dialog_chrome::inset);
    native::ui_style::drawLabel(device, {margin, client.bottom - tool_chrome::scaled(window, native::dialog_chrome::footer),
        client.right - tool_chrome::scaled(window, 280), client.bottom - margin},
        GetDpiForWindow(window), L"Applies to this game on its next start.",
        theme.background, theme.muted, native::ui_style::font::detailPixels);
}

bool saveGameRuntimeOptions(HWND window, GameRuntimeOptionsContext *context) {
    AppState *state = context->state;
    const auto requested = gameRuntimeChoicesFromWindow(window, *context);
    context->overrides = requested;
    const auto topperChoice = SendMessageW(
        GetDlgItem(window, kGameRuntimeTopperSourceId), CB_GETCURSEL, 0, 0);
    if (topperChoice != 1 || context->topperSource != L"image")
        context->topperSource = topperSourceFromChoice(topperChoice);
    const auto previous = state->workbench.gameSelections;
    const auto *table = selectedSimpleTable(state);
    if (!table) return false;
    auto *selection = gameSelection(state, *table, true);
    const auto tableFile = selectedTableFile(state, *table);
    if (context->topperSource == L"video" &&
        !kiki::native::backglass::topperInstalled(tableFile) &&
        kiki::native::backglass::staticTopperImageInstalled(tableFile))
        context->topperSource = L"image";
    selection->runtimeOverrides = context->overrides;
    selection->topperSource = context->topperSource;
    selection->showStartupMessages = SendMessageW(
        GetDlgItem(window, kGameRuntimeStartupMessagesId), BM_GETCHECK, 0, 0) == BST_CHECKED;
    std::wstring error;
    if (!kiki::native::workbench::saveSettings(state->paths, state->workbench,
                                                &error)) {
        state->workbench.gameSelections = previous;
        kiki::native::notice::show(window, error.c_str(), L"Game options were not saved",
                    MB_OK | MB_ICONERROR);
        return false;
    }
    if (const HWND picker = GetDlgItem(window, kRomProfileId)) {
        const auto index = SendMessageW(picker, CB_GETCURSEL, 0, 0);
        if (index >= 0 && index != context->originalProfile) {
            const auto profile = index ? native::utf8(context->profiles[index - 1]) : std::string{};
            if (!kiki::spike2::RomAssociation(context->rom).choose(profile)) {
                kiki::native::notice::show(window, L"Could not save kiki-profiles.ini in the ROM folder.",
                                           L"ROM profile was not saved", MB_OK | MB_ICONERROR);
                return false;
            }
            forgetInspectedRoots(state);
        }
    }
    state->settings.runtimeOptions =
        kiki::native::rom_launch::effectiveRuntimeOptions(
            state->workbench, selection);
    state->workspaceWindows.refresh();
    const auto profile = selectedTableProfileId(state, *table);
    if (context->topperSource == L"kiki" && kiki::native::artwork::venomTopper(profile))
        requestVenomTopperArtwork(state);
    else if (context->topperSource == L"kiki" && kiki::native::artwork::needsDndTopperPhotos(profile))
        requestDndTopperArtwork(state, false);
    else downloadEnabledTopperArtwork(state);
    refreshSelectedTopperState(state);
    return true;
}

LRESULT CALLBACK gameRuntimeOptionsProcedure(HWND window, UINT message,
                                             WPARAM wParam, LPARAM lParam) {
    auto *context = reinterpret_cast<GameRuntimeOptionsContext *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        return TRUE;
    }
    if (!context) return DefWindowProcW(window, message, wParam, lParam);
    if (message == WM_DRAWITEM) {
        const auto &item = *reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
        if (item.CtlType == ODT_STATIC) {
            const auto &theme = context->brushes.theme();
            if (isGameRuntimeHeading(item.CtlID)) {
                native::dialog_chrome::heading(item, theme);
            } else {
                wchar_t label[512]{};
                GetWindowTextW(item.hwndItem, label, static_cast<int>(std::size(label)));
                const auto dpi = native::dpi_scaling::forWindow(window);
                if (item.CtlID == kGameRuntimeSummaryId) {
                    const std::wstring_view text(label);
                    const auto split = text.find(L"\r\n");
                    RECT line = item.rcItem;
                    line.bottom = (line.top + line.bottom)/2;
                    native::ui_style::drawLabel(item.hDC, line, dpi, text.substr(0, split),
                        theme.background, theme.muted, native::ui_style::surface_style::secondary);
                    if (split != text.npos) {
                        line.top = line.bottom;
                        line.bottom = item.rcItem.bottom;
                        native::ui_style::drawLabel(item.hDC, line, dpi, text.substr(split+2),
                            theme.background, theme.muted, native::ui_style::surface_style::secondary);
                    }
                } else {
                    native::ui_style::drawLabel(item.hDC, item.rcItem, dpi, label,
                        theme.background, theme.text, native::ui_style::surface_style::secondary);
                }
            }
            return TRUE;
        }
    }
    LRESULT result = 0;
    if (native::dialog_chrome::handleFrame(window, message, wParam, lParam,
                                            context->brushes,
                                            kGameRuntimeButtons, &result)) {
        if (message == WM_DPICHANGED) layoutGameRuntimeControls(window);
        return result;
    }
    switch (message) {
        case WM_CREATE:
            tool_chrome::applyFrame(window, context->brushes.theme());
            createGameRuntimeControls(window, context);
            return 0;
        case WM_PAINT:
            tool_chrome::paintBuffered(
                window, [window, context](HDC device, const RECT &client) {
                    paintGameRuntimeOptions(window, device, client, context);
                });
            return 0;
        case WM_COMMAND:
            if (HIWORD(wParam) == CBN_SELCHANGE &&
                isGameRuntimeOptionCombo(LOWORD(wParam))) {
                refreshGameRuntimeSummary(window, context);
                return 0;
            }
            if (LOWORD(wParam) == IDOK) {
                if (saveGameRuntimeOptions(window, context))
                    DestroyWindow(window);
                return 0;
            }
            if (LOWORD(wParam) == IDCANCEL ||
                LOWORD(wParam) == kGameRuntimeClose) {
                DestroyWindow(window);
                return 0;
            }
            break;
        case WM_CLOSE:
            DestroyWindow(window);
            return 0;
        case WM_DESTROY:
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            delete context;
            return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace

void showGameRuntimeOptionsWindow(AppState *state) {
    if (!state || !state->window) return;
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = gameRuntimeOptionsProcedure;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kGameRuntimeOptionsClass;
    if (!RegisterClassExW(&windowClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return;
    auto *context = new GameRuntimeOptionsContext;
    context->state = state;
    context->title = dashboardDisplayName(
        state, static_cast<size_t>(selectedSimpleTableIndex(state)));
    const auto rom = selectedRomRoot(state, *table);
    const auto &root = inspectRootForListing(state, rom);
    const auto &platform = root.runtime.platform;
    if (platform == "spike2" && root.kind == "rom_set") {
        context->rom = rom;
        const kiki::spike2::RomAssociation association(context->rom);
        context->detected = native::wide(association.detected);
        for (const auto &id : native::rom_set::spike2ProfileIds())
            context->profiles.push_back(native::wide(id));
        const auto selected = std::find(context->profiles.begin(), context->profiles.end(),
                                        native::wide(association.selected));
        if (selected != context->profiles.end())
            context->originalProfile = 1 + static_cast<int>(selected - context->profiles.begin());
    }
    const auto *selection = gameSelection(state, *table, false);
    context->showStartupMessages = kiki::native::workbench::gameShowsStartupMessages(selection, platform);
    if (selection) {
        context->overrides = selection->runtimeOverrides;
        context->topperSource = selection->topperSource;
    }
    const std::wstring tableFile = selectedTableFile(state, *table);
    context->topperVideoAvailable =
        !tableFile.empty() &&
        (kiki::native::backglass::topperInstalled(tableFile) ||
         kiki::native::backglass::staticTopperImageInstalled(tableFile));
    /* The Kiki topper is a live-LED bundle or an installed
     * screen-composited image (Venom-style, from the Drive library). */
    context->topperLedAvailable =
        !tableFile.empty() &&
        kiki::native::backglass::topperImageInstalled(tableFile) &&
        !kiki::native::backglass::staticTopperImageInstalled(tableFile);
    const std::wstring profile = selectedTableProfileId(state, *table);
    if (kiki::native::artwork::venomTopper(profile))
        context->topperLedAvailable = true;
    if (!context->topperLedAvailable && !profile.empty()) {
        const kiki::native::playfield_bundles::OverlayProvider provider(
            &kiki::native::playfield_bundles::applicationProvider(),
            (std::filesystem::path(state->paths.dataRoot) /
             L"playfield-layouts").wstring());
        context->topperLedAvailable =
            kiki::native::topper_export::topperOverlayAvailable(provider,
                                                                profile);
    }
    context->brushes.updateDialog(state->workbench.launchpadPalette);
    HWND window = tool_chrome::createOwnedWindow(
        GetModuleHandleW(nullptr), state->window, kGameRuntimeOptionsClass,
        L"Game startup settings", kGameRuntimeWidth,
        kGameRuntimeHeight + (context->profiles.empty() ? 0 : kRomProfileRow),
        context, tool_chrome::OwnedWindowKind::Dialog);
    if (!window) {
        delete context;
        return;
    }
    kiki::native::owned_dialog::runLoop(
        state->window, window,
        GetDlgItem(window, kFirstGameRuntimeOptionId));
}

}  // namespace kiki::gadget_app
