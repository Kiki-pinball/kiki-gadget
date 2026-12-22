#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "platform/windows/style/SurfaceStyle.h"
#include "PreviousRuntime.h"
#include <windows.h>
#include "platform/windows/style/Style.h"

#include "LedReplayWindowDetail.h"

#include "../logs/LogLocations.h"
#include "modules/game_library/discovery/GameDiscovery.h"
#include "modules/game_library/inspection/RootInspection.h"
#include "modules/workspace/tooling/FirmwareArtworkProvider.h"
#include "modules/workspace/tooling/PlayfieldBundleLayouts.h"
#include "modules/workspace/tooling/PlayfieldBundleResources.h"
#include "platform/windows/GdiplusImageFromBytes.h"

#include <algorithm>
#include <filesystem>

namespace kiki::native::led_replay_window {

Window::Impl::~Impl() {
    stopLoading();
    if (window) DestroyWindow(window);
    if (fixedFont) DeleteObject(fixedFont);
}

std::wstring Window::Impl::palette() const {
    return settings ? settings->launchpadPalette : L"purple";
}

void Window::Impl::applyTheme() {
    if (!window || !brushes.update(palette())) return;
    tool_chrome::applyFrame(window, brushes.theme());
    tool_chrome::applyListTheme(GetDlgItem(window, detail::IdCommands), brushes.theme());
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW |
                     RDW_NOERASE);
}

void Window::Impl::togglePinned() {
    if (!window) return;
    pinPreferenceExplicit = true;
    tool_chrome::setPinned(window, !tool_chrome::pinned(window));
    InvalidateRect(GetDlgItem(window, detail::IdPin), nullptr, FALSE);
    savePlacement();
}

void Window::Impl::savePlacement() const {
    if (window && paths)
        tool_placement::save(window, *paths, detail::kPlacementScope,
                             detail::kPlacementKey, pinPreferenceExplicit);
}

void Window::Impl::setStatus(const std::wstring &text) const {
    SetWindowTextW(GetDlgItem(window, detail::IdStatus), text.c_str());
}

HWND Window::Impl::add(const wchar_t *className, const wchar_t *text,
                       DWORD style, int id) const {
    return tool_chrome::addChild(window, instance, className, text, style, id);
}

void Window::Impl::createControls() {
    add(L"BUTTON", L"Choose log", BS_PUSHBUTTON, detail::IdChoose);
    add(L"BUTTON", L"Analyze", BS_PUSHBUTTON, detail::IdAnalyze);
    HWND filter = add(L"COMBOBOX", L"Traffic filter", CBS_DROPDOWNLIST | WS_TABSTOP, detail::IdFilter);
    for (const auto *label : {L"All recorded traffic", L"Lights + unknown / shared", L"Lights only"})
        SendMessageW(filter, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
    SendMessageW(filter, CB_SETCURSEL, 0, 0);
    HWND emphasis = add(L"COMBOBOX", L"No-op highlighting", CBS_DROPDOWNLIST | WS_TABSTOP, detail::IdNoopHighlight);
    for (const auto *label : {L"Highlight no-ops", L"Normal row colors"})
        SendMessageW(emphasis, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
    SendMessageW(emphasis, CB_SETCURSEL, 0, 0);
    HWND display = add(L"COMBOBOX", L"Brightness display", CBS_DROPDOWNLIST | WS_TABSTOP, detail::IdDisplay);
    for (const auto *label : {L"Runtime output", L"Inspector: modeled fades", L"Inspector: recorded targets"})
        SendMessageW(display, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
    SendMessageW(display, CB_SETCURSEL, 0, 0);
    HWND reportModeControl = add(L"COMBOBOX", L"Report view", CBS_DROPDOWNLIST | WS_TABSTOP, detail::IdReportMode);
    for (const auto *label : {L"Frame details", L"Inspector lamp states", L"Command coverage"})
        SendMessageW(reportModeControl, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
    SendMessageW(reportModeControl, CB_SETCURSEL, 0, 0);
    add(L"BUTTON", L"Fade comparison", BS_PUSHBUTTON, detail::IdFadeTrace);
    add(L"BUTTON", L"Current runtime...", BS_PUSHBUTTON, detail::IdRuntimeA);
    add(L"BUTTON", L"Previous runtime...", BS_PUSHBUTTON, detail::IdRuntimeB);
    add(L"STATIC", L"Current defaults to the installed runtime. Select Previous runtime to compare another build.", SS_LEFT | SS_CENTERIMAGE | SS_PATHELLIPSIS, detail::IdRuntimeNames);
    add(L"BUTTON", L"Pin window", BS_PUSHBUTTON, detail::IdPin);
    add(L"BUTTON", L"Close window", BS_PUSHBUTTON, detail::IdClose);
    add(L"STATIC", L"Choose a recorded light sequence.",
        SS_LEFT | SS_CENTERIMAGE | SS_PATHELLIPSIS, detail::IdPath);
    add(L"EDIT", L"", ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY |
        WS_BORDER | WS_VSCROLL | WS_TABSTOP, detail::IdReport);
    SendMessageW(GetDlgItem(window, detail::IdReport), EM_SETLIMITTEXT, 0x7ffffffe, 0);
    add(L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE, detail::IdStatus);
    HWND source = add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP,
                      detail::IdSource);
    SendMessageW(source, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Current runtime"));
    SendMessageW(source, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Previous runtime"));
    SendMessageW(source, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Side by side"));
    SendMessageW(source, CB_SETCURSEL, 2, 0);
    HWND rate = add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, detail::IdSpeed);
    for (const wchar_t *label : {L"0.25x", L"0.5x", L"1x", L"2x"})
        SendMessageW(rate, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
    SendMessageW(rate, CB_SETCURSEL, 2, 0);
    add(L"BUTTON", L"Play", BS_PUSHBUTTON, detail::IdPlay);
    add(L"BUTTON", L"Forward", BS_PUSHBUTTON, detail::IdStep);
    add(L"BUTTON", L"Back", BS_PUSHBUTTON, detail::IdBack);
    add(L"BUTTON", L"Next difference", BS_PUSHBUTTON, detail::IdDifference);
    add(L"STATIC", L"Before first command", SS_LEFT | SS_CENTERIMAGE | SS_ENDELLIPSIS, detail::IdCursor);
    add(L"BUTTON", L"Previous page", BS_PUSHBUTTON, detail::IdPreviousPage);
    add(L"BUTTON", L"Next page", BS_PUSHBUTTON, detail::IdNextPage);
    HWND commands = add(WC_LISTVIEWW, L"Commands", LVS_REPORT | LVS_OWNERDATA |
        LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP | WS_BORDER, detail::IdCommands);
    ListView_SetExtendedListViewStyle(commands, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    tool_chrome::applyListTheme(commands, brushes.theme());
    LVCOLUMNW column{};
    column.mask = LVCF_TEXT | LVCF_WIDTH;
    column.pszText = const_cast<wchar_t *>(L"Record / time / layer / command");
    column.cx = detail::scaled(window, 800);
    ListView_InsertColumn(commands, 0, &column);
    add(L"BUTTON", L"Restart", BS_PUSHBUTTON, detail::IdRestart);
    add(L"BUTTON", L"Final", BS_PUSHBUTTON, detail::IdFinal);
    add(TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, detail::IdTimeline);
    SendMessageW(GetDlgItem(window, detail::IdTimeline), TBM_SETRANGE, FALSE,
                 MAKELPARAM(0, 10000));
    add(L"STATIC", L"0:00.000 / 0:00.000", SS_LEFT | SS_CENTERIMAGE, detail::IdTime);
    add(L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE, detail::IdSelection);
    add(L"STATIC", L"Captured output", SS_CENTER | SS_CENTERIMAGE, detail::IdCapturedLabel);
    add(L"STATIC", L"Current decoder", SS_CENTER | SS_CENTERIMAGE, detail::IdCurrentLabel);
    createFixedFont();
    syncControls();
}

void Window::Impl::createFixedFont() {
    HFONT previous = fixedFont;
    fixedFont = kiki::native::ui_style::createPixelFont(-detail::scaled(window, kiki::native::ui_style::font::codePixels), FW_NORMAL, kiki::native::ui_style::font::fixedFace);
    if (fixedFont)
        SendMessageW(GetDlgItem(window, detail::IdReport), WM_SETFONT,
                     reinterpret_cast<WPARAM>(fixedFont), TRUE);
    if (previous) DeleteObject(previous);
}

bool Window::Impl::comparing() const {
    return SendMessageW(GetDlgItem(window, detail::IdSource), CB_GETCURSEL, 0, 0) == 2;
}

bool Window::Impl::showingCurrent() const {
    return SendMessageW(GetDlgItem(window, detail::IdSource), CB_GETCURSEL, 0, 0) == 1;
}

RECT Window::Impl::pane(bool current) const {
    RECT client{};
    GetClientRect(window, &client);
    const int margin = detail::scaled(window, ui_style::surface_style::tool::margin);
    const int split = client.right * (comparing() ? 56 : 44) / 100;
    RECT area{margin, tool_chrome::headerHeight(window) + detail::scaled(window, 136),
              split - margin, client.bottom - detail::scaled(window, 180)};
    if (comparing()) {
        const int middle = (area.left + area.right) / 2;
        const int halfGap = detail::scaled(window, 4);
        if (current) area.left = middle + halfGap;
        else area.right = middle - halfGap;
    }
    return area;
}

RECT Window::Impl::canvas(bool current) const {
    RECT available = pane(current);
    available.top += detail::scaled(window, 36);
    return light_view::fitImage(available, playfieldImage.get());
}

void Window::Impl::layout() const {
    RECT client{};
    GetClientRect(window, &client);
    const int m = detail::scaled(window, ui_style::surface_style::tool::margin);
    const int gap = detail::scaled(window, 8);
    const int h = detail::scaled(window, 32);
    const int top = tool_chrome::headerHeight(window) + m;
    tool_chrome::layoutHeaderIcons(window, client, detail::IdPin, detail::IdClose);
    MoveWindow(GetDlgItem(window, detail::IdChoose), m, top, detail::scaled(window, 104), h, TRUE);
    MoveWindow(GetDlgItem(window, detail::IdAnalyze), m + detail::scaled(window, 114),
               top, detail::scaled(window, 90), h, TRUE);
    MoveWindow(GetDlgItem(window, detail::IdFilter), m + detail::scaled(window, 220),
               top, detail::scaled(window, 230), h * 6, TRUE);
    MoveWindow(GetDlgItem(window, detail::IdNoopHighlight), m + detail::scaled(window, 462),
               top, detail::scaled(window, 184), h * 6, TRUE);
    MoveWindow(GetDlgItem(window, detail::IdDisplay), m + detail::scaled(window, 658),
               top, detail::scaled(window, 180), h * 6, TRUE);
    MoveWindow(GetDlgItem(window, detail::IdPath), m, top + h + gap,
               client.right - 2 * m - detail::scaled(window, 386), h, TRUE);
    MoveWindow(GetDlgItem(window, detail::IdFadeTrace), client.right - m - detail::scaled(window, 378),
               top + h + gap, detail::scaled(window, 160), h, TRUE);
    MoveWindow(GetDlgItem(window, detail::IdReportMode), client.right - m - detail::scaled(window, 210),
               top + h + gap, detail::scaled(window, 210), h * 6, TRUE);
    const int runtimeRow = top + 2 * h + 2 * gap;
    MoveWindow(GetDlgItem(window, detail::IdRuntimeA), m, runtimeRow, detail::scaled(window, 150), h, TRUE);
    MoveWindow(GetDlgItem(window, detail::IdRuntimeB), m + detail::scaled(window, 158), runtimeRow, detail::scaled(window, 150), h, TRUE);
    MoveWindow(GetDlgItem(window, detail::IdRuntimeNames), m + detail::scaled(window, 320), runtimeRow, client.right - 2*m - detail::scaled(window, 320), h, TRUE);
    const int contentTop = top + 3 * h + 3 * gap;
    const int split = client.right * (comparing() ? 56 : 44) / 100;
    for (bool current : {false, true}) {
        HWND label = GetDlgItem(window, current ? detail::IdCurrentLabel : detail::IdCapturedLabel);
        const RECT area = pane(current);
        MoveWindow(label, area.left, area.top, area.right - area.left, h, TRUE);
        ShowWindow(label, comparing() || current == showingCurrent() ? SW_SHOW : SW_HIDE);
    }
    const int bottom = client.bottom - detail::scaled(window, 140);
    const int commandHeight = std::max(h * 3, (bottom - contentTop) / 2);
    MoveWindow(GetDlgItem(window, detail::IdCommands), split, contentTop,
               client.right - split - m, commandHeight, TRUE);
    MoveWindow(GetDlgItem(window, detail::IdCursor), split, contentTop + commandHeight,
               client.right - split - m - detail::scaled(window, 230), h, TRUE);
    MoveWindow(GetDlgItem(window, detail::IdPreviousPage), client.right - m - detail::scaled(window, 220),
               contentTop + commandHeight, detail::scaled(window, 116), h, TRUE);
    MoveWindow(GetDlgItem(window, detail::IdNextPage), client.right - m - detail::scaled(window, 96),
               contentTop + commandHeight, detail::scaled(window, 96), h, TRUE);
    MoveWindow(GetDlgItem(window, detail::IdReport), split, contentTop + commandHeight + h,
               client.right - split - m, std::max(h, bottom - contentTop - commandHeight - h), TRUE);
    MoveWindow(GetDlgItem(window, detail::IdSelection), m, bottom - h,
               split - 2 * m, h, TRUE);
    int x = m;
    for (const auto &control : std::array<std::pair<int, int>, 8>{{
             {detail::IdSource, 156}, {detail::IdSpeed, 64}, {detail::IdPlay, 64},
             {detail::IdBack, 60}, {detail::IdStep, 76}, {detail::IdRestart, 72},
             {detail::IdFinal, 60}, {detail::IdDifference, 124}}}) {
        const int width = detail::scaled(window, control.second);
        MoveWindow(GetDlgItem(window, control.first), x, bottom + gap, width,
                   control.first == detail::IdSource || control.first == detail::IdSpeed
                       ? h * 6 : h, TRUE);
        x += width + gap;
    }
    const int timelineY = bottom + h + 2 * gap;
    MoveWindow(GetDlgItem(window, detail::IdTimeline), m, timelineY,
               std::max(1, static_cast<int>(client.right) - 2 * m - detail::scaled(window, 210)), h, TRUE);
    MoveWindow(GetDlgItem(window, detail::IdTime), client.right - m - detail::scaled(window, 200),
               timelineY, detail::scaled(window, 200), h, TRUE);
    MoveWindow(GetDlgItem(window, detail::IdStatus), m, client.bottom - m - h,
               client.right - 2 * m, h, TRUE);
}

void Window::Impl::loadPlayfield() {
    namespace pf = game_library::playfield;
    playfieldLayout = {};
    playfieldImage.reset();
    playfieldError.clear();
    std::wstring source;
    namespace pb = playfield_bundles;
    // The embedded bundles, under the viewer's saved layout edits, with the
    // selected game's declared service artwork available in either install form.
    const auto developerRoot = pb::developerBundleRoot(
        settings ? settings->layoutEditorGadgetRoot : L"",
        paths ? paths->applicationDirectory : L"");
    std::unique_ptr<pb::Provider> base;
    if (developerRoot.empty()) {
        base = std::make_unique<pb::OverlayProvider>(
            &pb::applicationProvider(),
            paths ? (std::filesystem::path(paths->dataRoot) / "playfield-layouts").wstring()
                  : std::wstring());
    } else {
        base = std::make_unique<pb::DirectoryProvider>(developerRoot);
    }
    const pb::FirmwareArtworkProvider bundles(std::move(base), replayGame.gamePath);
    bool fromBundle = false;
    std::string bundlePlatform;
    if (source.empty() && playfieldError.empty() && !replayGame.profile.empty()) {
        std::wstring bundleProfile;
        fromBundle = pb::loadLayoutForProfile(bundles, replayGame.profile, &playfieldLayout,
                                              &bundleProfile, &playfieldError, &bundlePlatform);
    }
    if (!fromBundle && playfieldError.empty() && !replayGame.tableDirectory.empty())
        pf::loadForTable(replayGame.tableDirectory, &playfieldLayout, &source, &playfieldError);
    if (!fromBundle && source.empty() && playfieldError.empty()) {
        std::wstring baselineProfile;
        pf::loadBuiltInForTable(replayGame.title, &playfieldLayout, &baselineProfile, &playfieldError);
        if (!replayGame.profile.empty() && _wcsicmp(baselineProfile.c_str(), replayGame.profile.c_str()) != 0) {
            playfieldLayout = {};
            playfieldError.clear();
        }
    }
    // Editor bundles are authoritative; firmware is only a fallback.
    if (!fromBundle && source.empty() && playfieldError.empty() && !replayGame.profile.empty() &&
        bundlePlatform != "spike1" &&
        !regularFile(pf::imagePath(replayGame.tableDirectory))) {
        std::vector<pf::FirmwareLamp> lamps;
        for (const auto &lamp : lampInventory)
            lamps.push_back({lamp.manualId, lamp.slot, lamp.index, lamp.name});
        if (pf::loadFirmwareForGame(replayGame.gamePath, replayGame.profile,
                                    lamps, &playfieldLayout))
            source = L"selected ROM service-menu layout";
    }
    if (fromBundle) {
        if (const auto bytes = pb::playfieldArtworkForProfile(bundles, replayGame.profile))
            playfieldImage = gdiplusImageFromBytes(*bytes);
        if (!playfieldImage && playfieldError.empty())
            playfieldError = L"The layout editor's playfield artwork is unavailable.";
        return;
    }
    std::wstring image = pf::imagePath(replayGame.tableDirectory);
    if (!regularFile(image) && !replayGame.profile.empty() && playfieldError.empty())
        image = pf::firmwareImagePath(replayGame.gamePath,
            replayGame.profile, playfieldLayout, &playfieldError);
    if (regularFile(image)) {
        auto loaded = std::make_unique<Gdiplus::Image>(image.c_str(), FALSE);
        if (loaded->GetLastStatus() == Gdiplus::Ok) playfieldImage = std::move(loaded);
    } else if (fromBundle) {
        if (const auto bytes = pb::playfieldArtworkForProfile(bundles, replayGame.profile))
            playfieldImage = gdiplusImageFromBytes(*bytes);
    }
}

std::vector<light_view::Lamp> Window::Impl::lamps(bool current) const {
    std::vector<light_view::Lamp> result;
    for (std::size_t i = 0; i < lampInventory.size(); ++i) {
        if (runtimeRendering && !runtimeTimelines[current ? 1 : 0].hasLamp(i)) continue;
        const auto &lamp = lampInventory[i];
        const int level = lampLevel(current, i);
        result.push_back({lamp.manualId, lamp.name, lamp.kind,
                          static_cast<double>(level), level != 0});
    }
    return result;
}

void Window::Impl::paintView(HDC device, const RECT &) const {
    for (bool current : {false, true}) {
        if (!comparing() && current != showingCurrent()) continue;
        const RECT area = canvas(current);
        light_view::paint(device, area, playfieldImage.get(), lamps(current),
                          playfieldLayout.lamps, selectedLamp,
                          detail::scaled(window, 100) / 100.0, 20);
        if (lampInventory.empty() || (runtimeRendering && runtimeTimelines[current ? 1 : 0].samples.empty())) {
            RECT label = area;
            SetBkMode(device, TRANSPARENT);
            SetTextColor(device, brushes.theme().muted);
            const auto message = runtimeRendering && !runtimeTimelines[current ? 1 : 0].error.empty()
                ? runtimeTimelines[current ? 1 : 0].error : L"Load a recording to prepare runtime playback.";
            DrawTextW(device, message.c_str(), -1, &label, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
        }
    }
}

void Window::Impl::updateSelection() const {
    std::wstring label;
    for (const auto &lamp : lampInventory) {
        if (lamp.manualId != selectedLamp) continue;
        const auto level = [&](bool current) {
            if (runtimeRendering) {
                if (runtimeTimelines[current ? 1 : 0].samples.empty() ||
                    !runtimeTimelines[current ? 1 : 0].hasLamp(static_cast<std::size_t>(&lamp - lampInventory.data())))
                    return std::wstring(L"unavailable");
                return std::to_wstring(lampLevel(current, static_cast<std::size_t>(&lamp - lampInventory.data())));
            }
            const auto *t = playback.transition(current, lamp.slot, lamp.index);
            if (!t) return std::wstring(L"unobserved");
            return std::to_wstring(playback.displayLevel(current, lamp.slot, lamp.index, modeled)) +
                (modeled && !t->known(playback.offset()) ? L" (target fallback)" : L"");
        };
        label = lamp.manualId + L"  \u00b7  " + lamp.name;
        if (comparing())
            label += (runtimeRendering ? L"  |  A: " : L"  |  Captured: ") + level(false) +
                     (runtimeRendering ? L"  B: " : L"  Current: ") + level(true);
        else label += L"  |  " + level(showingCurrent());
        break;
    }
    tool_chrome::setTextIfChanged(GetDlgItem(window, detail::IdSelection), label.c_str());
}

void Window::Impl::selectLamp(int x, int y) {
    selectedLamp.clear();
    for (bool current : {false, true}) {
        if (!comparing() && current != showingCurrent()) continue;
        const RECT area = canvas(current);
        const POINT point{x, y};
        if (!PtInRect(&area, point)) continue;
        selectedLamp = light_view::hitTest(area, lamps(current), playfieldLayout.lamps,
                                          x, y, detail::scaled(window, 100) / 100.0);
        break;
    }
    updatePlaybackView();
}

void Window::Impl::choose() {
    if (loading.valid()) return;
    const std::wstring newestRun = launchSettings
        ? log_locations::newestRunDirectory(log_locations::localRunsRoot(
              launchSettings->statePath, launchSettings->profileId)) : std::wstring();
    const std::wstring selected = detail::chooseLog(dialogOwner ? dialogOwner : window, !newestRun.empty()
        ? newestRun : paths ? paths->logDirectory : std::wstring());
    if (selected.empty()) return;
    logPath = selected;
    SetWindowTextW(GetDlgItem(window, detail::IdPath), logPath.c_str());
    analyze();
}

void Window::Impl::analyze() {
    if (loading.valid()) {
        cancelLoading = true;
        setStatus(L"Cancelling recording load...");
        return;
    }
    pause();
    comparison = {};
    commandCoverage.clear();
    runtimeTimelines = {}; runtimeDifferences.clear(); runtimeInputDescription.clear();
    commandRows.clear();
    commandPageStart = 0;
    inspectedCursor = static_cast<std::size_t>(-1);
    ListView_SetItemCount(GetDlgItem(window, detail::IdCommands), 0);
    playback.reset(&comparison, false);
    lampInventory.clear();
    selectedLamp.clear();
    playfieldLayout = {}; playfieldImage.reset(); playfieldError.clear();
    replayGame = {};
    SetWindowTextW(GetDlgItem(window, detail::IdReport), L"");
    SetWindowTextW(GetDlgItem(window, detail::IdSelection), L"");
    SendMessageW(GetDlgItem(window, detail::IdSource), CB_SETCURSEL, runtimeRendering ? 2 : 0, 0);
    layout();
    InvalidateRect(window, nullptr, FALSE);
    updatePlaybackView();
    if (logPath.empty()) { setStatus(L"Choose a recorded light sequence first."); return; }
    const std::wstring runtimePath = runtime && runtime->running()
        ? runtime->runtimePath() : launchSettings ? launchSettings->runtimePath : std::wstring();
    const auto fallback = selectedGame;
    const auto directories = settings ? settings->tableDirectories : std::vector<std::wstring>();
    if (runtimePath.empty()) {
        setStatus(L"Choose an installed runtime before loading a recording."); return;
    }
    // Fall back to the installed runtime if no comparison build is available.
    if (runtimeA.empty()) runtimeA = runtimePath;
    if (runtimeB.empty() && paths)
        runtimeB = previous_runtime::previousRuntime(paths->dataRoot, std::filesystem::path(runtimePath).filename().wstring());
    if (runtimeB.empty()) runtimeB = runtimePath;
    runtimeLabels();
    renderingRuntime = 0; renderingMs = 0;
    cancelLoading = false;
    loadingBytes = 0;
    displayedLoadingMiB = 0;
    setStatus(L"Loading recording... 0 MiB read. Cancel load stops the operation.");
    try {
        loading = std::async(std::launch::async,
            [this, runtimePath, fallback, directories, path = logPath, choices = std::array<std::wstring,2>{runtimeA,runtimeB}] {
                LoadResult result;
                try {
                    const auto progress = [this](std::uint64_t bytes) {loadingBytes = bytes; return !cancelLoading.load();};
                    led_replay::RecordingProfile identity;
                    if (!led_replay::recordingProfileFile(path, fallback.profile, &identity, &result.error, progress)) return result;
                    const auto &profile = identity.id;
                    std::vector<led_replay::ReplayGame> games;
                    for (const auto &table : discoverRegisteredTables(directories)) {
                        if (cancelLoading) return result;
                        if (_wcsicmp(table.profileId.c_str(), profile.c_str()) == 0)
                            games.push_back({table.profileId, table.title, table.directory, {}});
                        for (const auto &rootPath : table.extractedRomRoots) {
                            const auto root = inspect::inspectRoot(rootPath);
                            const auto rootProfile = wide(root.identity.gameId + "/" + root.identity.version);
                            if (_wcsicmp(rootProfile.c_str(), profile.c_str()) == 0 && !root.runtime.gameBinary.empty())
                                games.push_back({profile, table.title, table.directory, joinPath(rootPath, wide(root.runtime.gameBinary))});
                        }
                    }
                    result.game = led_replay::recordingGame(identity, path, fallback, games);
                    led_replay::RuntimeDecoder decoder;
                    result.success = decoder.open(runtimePath, &result.error) &&
                        decoder.lamps(profile, &result.lamps, &result.error) &&
                        led_replay::compareLogFile(path, profile,
                            led_replay::RuntimeDecoder::callback, &decoder,
                            &result.comparison, &result.error,
                            [this](std::uint64_t bytes) {
                                loadingBytes = bytes;
                                return !cancelLoading.load();
                            });
                    if (result.success && !cancelLoading) {
                        result.coverage = led_replay::coverageReport(result.comparison);
                        led_replay::LightingStream stream;
                        std::wstring streamError;
                        if (led_replay::lightingStream(result.comparison, &stream, &streamError, profile)) {
                            result.runtimeInputDescription = stream.description;
                            for (unsigned i = 0; i < 2 && !cancelLoading; ++i) {
                                renderingRuntime = i + 1;
                                led_replay::renderLightingRuntime(choices[i], profile, stream, result.lamps,
                                    &result.runtimeTimelines[i], [this](std::uint64_t ms) {renderingMs = ms; return !cancelLoading.load();});
                                if (!result.runtimeTimelines[i].samples.empty()) result.comparison.runtimeDurationMs =
                                    std::max(result.comparison.runtimeDurationMs, result.runtimeTimelines[i].samples.back().ms);
                            }
                            result.runtimeDifferences = led_replay::lightingDifferences(result.runtimeTimelines[0], result.runtimeTimelines[1]);
                        } else for (auto &timeline : result.runtimeTimelines) timeline.error = streamError;
                    }
                } catch (const std::exception &) {
                    result.error = L"The LED recording could not be loaded. There may not be enough memory.";
                }
                return result;
            });
        if (!SetTimer(window, 2, 100, nullptr)) {
            stopLoading();
            setStatus(L"Windows could not start recording progress updates.");
        }
        syncControls();
    } catch (const std::exception &) {
        setStatus(L"Windows could not start loading the LED recording.");
    }
}

void Window::Impl::stopLoading() {
    cancelLoading = true;
    if (loading.valid()) {
        loading.wait();
        loading = {};
    }
    if (window) KillTimer(window, 2);
}

void Window::Impl::pollLoading() {
    if (!loading.valid()) return;
    if (loading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        if (renderingRuntime.load()) {
            setStatus(L"Preparing runtime " + std::wstring(renderingRuntime.load() == 1 ? L"A" : L"B") +
                L" at " + std::to_wstring(renderingMs.load()/1000) + L" seconds. Cancel load stops preparation.");
            return;
        }
        const auto mib = loadingBytes.load() / (1024 * 1024);
        if (!cancelLoading && mib != displayedLoadingMiB) {
            displayedLoadingMiB = mib;
            setStatus(L"Loading recording... " + std::to_wstring(mib) +
                      L" MiB read. Cancel load stops the operation.");
        }
        return;
    }
    KillTimer(window, 2);
    auto result = loading.get();
    if (cancelLoading || !result.success) {
        syncControls();
        setStatus(cancelLoading ? L"Loading the LED recording was cancelled." : result.error);
        return;
    }
    replayGame = std::move(result.game);
    runtimeTimelines = std::move(result.runtimeTimelines);
    runtimeDifferences = std::move(result.runtimeDifferences);
    runtimeLabels();
    runtimeInputDescription = std::move(result.runtimeInputDescription);
    comparison = std::move(result.comparison);
    commandCoverage = std::move(result.coverage);
    lampInventory = std::move(result.lamps);
    loadPlayfield();
    InvalidateRect(window, nullptr, FALSE);
    playback.reset(&comparison, false);
    inspectedCursor = static_cast<std::size_t>(-1);
    rebuildCommandRows();
    updatePlaybackView();
    updateReport();
    setStatus(!comparison.timed ? L"Timestamps are incomplete. Use Step to inspect packets." :
        comparison.rejectedPackets ? L"Recording ready. Some current outputs are unavailable; inspect each command's status." :
        L"Ready. Select a command, step Back/Forward, or play both views.");
    if (runtimeRendering) setStatus(led_replay::lightingPlaybackStatus(runtimeTimelines[0], runtimeTimelines[1]));
}

void Window::Impl::syncControls() const {
    EnableWindow(GetDlgItem(window, detail::IdChoose), !loading.valid());
    for (int id : {detail::IdRuntimeA,detail::IdRuntimeB}) EnableWindow(GetDlgItem(window,id), !loading.valid());
    tool_chrome::setTextIfChanged(GetDlgItem(window, detail::IdAnalyze),
                                 loading.valid() ? L"Cancel load" : L"Analyze");
    const bool loaded = !commandRows.empty();
    EnableWindow(GetDlgItem(window, detail::IdFilter), !loading.valid());
    EnableWindow(GetDlgItem(window, detail::IdPreviousPage), !loading.valid() && commandPageStart > 0);
    EnableWindow(GetDlgItem(window, detail::IdNextPage), !loading.valid() &&
                 commandPageStart + commandPageCount() < commandRows.size());
    EnableWindow(GetDlgItem(window, detail::IdBack), loaded && playback.cursor() > 0);
    EnableWindow(GetDlgItem(window, detail::IdDifference), loaded && (runtimeRendering ? !runtimeDifferences.empty() : comparison.differingPackets > 0));
    for (int id : {detail::IdSource, detail::IdStep, detail::IdRestart, detail::IdFinal})
        EnableWindow(GetDlgItem(window, id), loaded);
    for (int id : {detail::IdPlay, detail::IdSpeed, detail::IdTimeline})
        EnableWindow(GetDlgItem(window, id), loaded && comparison.timed);
    tool_chrome::setTextIfChanged(GetDlgItem(window, detail::IdPlay),
                                   playing ? L"Pause" : L"Play");
}

void Window::Impl::updatePlaybackView(bool repaint) {
    syncControls();
    updateCommand();
    const auto clock = [](std::uint64_t ms) {
        wchar_t text[64]{};
        swprintf_s(text, L"%llu:%02llu.%03llu", ms / 60000, ms / 1000 % 60, ms % 1000);
        return std::wstring(text);
    };
    const std::wstring time = clock(playback.offset()) + L" / " + clock(playback.duration());
    updateSelection();
    if (reportMode == 1 && !playing) updateReport();
    for (bool current : {false,true}) {
        const std::wstring label = runtimeRendering ? (current ? L"Previous runtime - actual output" : L"Current runtime - actual output") :
            std::wstring(current ? L"Current decoder" : L"Captured output") + (modeled ? L" - modeled fades" : L" - targets");
        tool_chrome::setTextIfChanged(GetDlgItem(window, current ? detail::IdCurrentLabel : detail::IdCapturedLabel), label.c_str());
    }
    SetWindowTextW(GetDlgItem(window, detail::IdTime), time.c_str());
    SendMessageW(GetDlgItem(window, detail::IdTimeline), TBM_SETPOS, TRUE,
                 playback.duration() ? playback.offset() * 10000 / playback.duration() : 0);
    if (repaint) {
        for (bool current : {false, true}) {
            if (!comparing() && current != showingCurrent()) continue;
            const RECT area = canvas(current);
            InvalidateRect(window, &area, FALSE);
        }
    }
}

void Window::Impl::pause() {
    if (window) KillTimer(window, 1);
    playing = false;
    if (window) syncControls();
}
void Window::Impl::play() {
    if (playing) { tick(); pause(); updatePlaybackView(); return; }
    if (comparison.packets.empty() || !comparison.timed) return;
    if (playback.finished()) restart();
    playbackStartedAt = GetTickCount64();
    playbackStartedOffset = playback.offset();
    playing = SetTimer(window, 1, 20, nullptr) != 0;
    syncControls();
    if (!playing) setStatus(L"Windows could not start the playback timer.");
}
void Window::Impl::tick() {
    if (!playing) return;
    const auto oldCursor = playback.cursor();
    const bool wasFading = modeled && playback.activeFades();
    playback.advance(playbackStartedOffset + static_cast<std::uint64_t>(
        (GetTickCount64() - playbackStartedAt) * speed));
    if (playback.finished()) pause();
    updatePlaybackView(runtimeRendering || oldCursor != playback.cursor() || !playing || wasFading || (modeled && playback.activeFades()));
}
void Window::Impl::step() {
    pause();
    playback.seekPacket(led_replay::nextVisibleCursor(commandRows, playback.cursor(), comparison.packets.size()));
    updatePlaybackView();
}
void Window::Impl::restart() {
    pause();
    playback.seekPacket(0);
    updatePlaybackView();
}
void Window::Impl::finalState() { pause(); playback.seek(playback.duration()); updatePlaybackView(); }
void Window::Impl::seek() {
    pause();
    const auto position = SendMessageW(GetDlgItem(window, detail::IdTimeline), TBM_GETPOS, 0, 0);
    playback.seek(playback.duration() * static_cast<std::uint64_t>(position) / 10000);
    updatePlaybackView();
}
void Window::Impl::changeSource() {
    pause();
    layout();
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_NOERASE);
    updatePlaybackView();
}
void Window::Impl::changeSpeed() {
    if (playing) tick();
    const auto selected = SendMessageW(GetDlgItem(window, detail::IdSpeed), CB_GETCURSEL, 0, 0);
    constexpr double speeds[]{0.25, 0.5, 1, 2};
    speed = selected >= 0 && selected < 4 ? speeds[selected] : 1;
    playbackStartedAt = GetTickCount64();
    playbackStartedOffset = playback.offset();
}

void Window::Impl::back() {
    pause(); playback.seekPacket(led_replay::previousVisibleCursor(commandRows, playback.cursor())); updatePlaybackView();
}
void Window::Impl::selectCommand(std::size_t index) {
    if (index >= comparison.packets.size()) return;
    pause(); playback.seekPacket(index + 1); updatePlaybackView();
}
void Window::Impl::nextDifference() {
    pause();
    if (runtimeRendering) {
        const auto point = std::upper_bound(runtimeDifferences.begin(), runtimeDifferences.end(),
            led_replay::RuntimeLightingPoint{playback.offset(), playback.cursor()});
        if (point != runtimeDifferences.end()) {playback.seekPoint(point->first, point->second); updatePlaybackView();}
        else setStatus(L"No later output differences. Restart to inspect earlier differences.");
        return;
    }
    for (std::size_t i = playback.cursor(); i < comparison.packets.size(); ++i) {
        if (comparison.packets[i].differs && led_replay::matchesTrafficFilter(comparison.packets[i], trafficFilter)) { selectCommand(i); return; }
    }
    setStatus(L"No later differences. Restart to inspect earlier differences.");
}

void Window::Impl::rebuildCommandRows() {
    commandRows = led_replay::visibleCommands(comparison, trafficFilter);
    setCommandPage(0);
    inspectedCursor = static_cast<std::size_t>(-1);
}

std::size_t Window::Impl::commandPageCount() const {
    return led_replay::commandPageSize(commandPageStart, commandRows.size());
}

void Window::Impl::setCommandPage(std::size_t start) {
    syncingCommands = true;
    ListView_SetItemState(GetDlgItem(window, detail::IdCommands), -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    commandPageStart = std::min(start, commandRows.size());
    ListView_SetItemCountEx(GetDlgItem(window, detail::IdCommands), commandPageCount(), LVSICF_NOSCROLL);
    syncingCommands = false;
}

void Window::Impl::changeCommandPage(bool next) {
    pause();
    const auto start = next ? commandPageStart + commandPageCount() :
        commandPageStart > led_replay::kCommandPageLimit ? commandPageStart - led_replay::kCommandPageLimit : 0;
    if (start >= commandRows.size()) return;
    setCommandPage(start);
    updateCommandSelection(false);
    followCommand(0);
    updateCommandPosition();
    syncControls();
}

void Window::Impl::changeFilter() {
    pause();
    const auto selected = SendMessageW(GetDlgItem(window, detail::IdFilter), CB_GETCURSEL, 0, 0);
    trafficFilter = selected == 2 ? led_replay::TrafficFilter::LightsOnly :
        selected == 1 ? led_replay::TrafficFilter::LightsAndUnknown : led_replay::TrafficFilter::All;
    rebuildCommandRows();
    updatePlaybackView();
    setStatus(std::to_wstring(commandRows.size()) + L" of " + std::to_wstring(comparison.packets.size()) +
              L" records visible. Filtering does not remove records from playback.");
}

void Window::Impl::changeNoopHighlight() {
    highlightNoops = SendMessageW(GetDlgItem(window, detail::IdNoopHighlight), CB_GETCURSEL, 0, 0) == 0;
    InvalidateRect(GetDlgItem(window, detail::IdCommands), nullptr, FALSE);
}

void Window::Impl::followCommand(std::size_t row) {
    if (row >= commandPageCount()) return;
    HWND list = GetDlgItem(window, detail::IdCommands);
    ListView_EnsureVisible(list, static_cast<int>(row), FALSE);
    const int page = std::max(1, ListView_GetCountPerPage(list));
    RECT item{};
    if (!ListView_GetItemRect(list, static_cast<int>(row), &item, LVIR_BOUNDS)) return;
    const int top = static_cast<int>(led_replay::commandTopRow(row, commandPageCount(), page));
    // Keep the cursor near the upper third, leaving upcoming commands visible.
    ListView_Scroll(list, 0, (top - ListView_GetTopIndex(list)) * (item.bottom - item.top));
}

void Window::Impl::updateCommandSelection(bool follow) {
    const auto cursor = playback.cursor();
    HWND list = GetDlgItem(window, detail::IdCommands);
    syncingCommands = true;
    ListView_SetItemState(list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    const auto selected = std::lower_bound(commandRows.begin(), commandRows.end(), cursor ? cursor - 1 : 0);
    if (selected != commandRows.end()) {
        const auto globalRow = static_cast<std::size_t>(selected - commandRows.begin());
        if (follow) {
            const auto start = led_replay::commandPageForRow(globalRow, commandPageStart, commandRows.size());
            if (start != commandPageStart) setCommandPage(start);
            syncingCommands = true;
        }
        const auto row = static_cast<int>(globalRow - commandPageStart);
        if (globalRow >= commandPageStart && globalRow < commandPageStart + commandPageCount() && cursor && *selected == cursor - 1)
            ListView_SetItemState(list, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        if (follow) followCommand(static_cast<std::size_t>(row));
    }
    syncingCommands = false;
    InvalidateRect(list, nullptr, FALSE);
}

void Window::Impl::updateCommandPosition() const {
    const auto cursor = playback.cursor();
    const std::wstring position = (cursor ? L"After record " + std::to_wstring(cursor) + L" / " +
        std::to_wstring(comparison.packets.size()) : L"Before first command") +
        L" | Rows " + std::to_wstring(commandPageCount() ? commandPageStart + 1 : 0) + L"-" +
        std::to_wstring(commandPageStart + commandPageCount()) + L" / " + std::to_wstring(commandRows.size());
    SetWindowTextW(GetDlgItem(window, detail::IdCursor), position.c_str());
}

void Window::Impl::updateCommand() {
    const auto cursor = playback.cursor();
    if (cursor == inspectedCursor) return;
    inspectedCursor = cursor;
    updateCommandSelection(true);
    updateCommandPosition();
    syncControls();
    if (reportMode != 0) return;
    updateReport();
}

void Window::Impl::changeDisplay() {
    const auto choice = SendMessageW(GetDlgItem(window, detail::IdDisplay), CB_GETCURSEL, 0, 0);
    runtimeRendering = choice == 0; modeled = choice != 2;
    const auto source = GetDlgItem(window, detail::IdSource);
    const auto selection = SendMessageW(source, CB_GETCURSEL, 0, 0);
    SendMessageW(source, CB_RESETCONTENT, 0, 0);
    for (const auto label : {runtimeRendering ? L"Current runtime" : L"Captured output", runtimeRendering ? L"Previous runtime" : L"Current decoder", L"Side by side"})
        SendMessageW(source, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
    SendMessageW(source, CB_SETCURSEL, selection < 0 ? 2 : selection, 0);
    if (runtimeRendering) setStatus(led_replay::lightingPlaybackStatus(runtimeTimelines[0], runtimeTimelines[1]));
    updateReport();
    updatePlaybackView();
}
void Window::Impl::changeReport() {
    pause();
    reportMode = static_cast<int>(SendMessageW(GetDlgItem(window, detail::IdReportMode), CB_GETCURSEL, 0, 0));
    updateReport();
}
void Window::Impl::updateReport() {
    const auto cursor = playback.cursor();
    if (reportMode != 0) {
        const auto report = (runtimeRendering ? runtimeReport() : L"PROTOCOL INSPECTOR\r\n") +
            (reportMode == 1 ? led_replay::lampStateReport(playback, lampInventory) : commandCoverage);
        tool_chrome::setTextIfChanged(GetDlgItem(window, detail::IdReport), report.c_str());
        return;
    }
    std::wstring report;
    if (!cursor) {
        report = L"Command debugger\r\nRecords: " + std::to_wstring(comparison.packets.size()) +
            L"  Differences: " + std::to_wstring(comparison.differingPackets) +
            L"\r\nMalformed: " + std::to_wstring(comparison.malformedPackets) +
            L"  Current unavailable: " + std::to_wstring(comparison.rejectedPackets) +
            L"\r\n\r\nForward and Back move between visible records, processing intervening records in order. Selecting a row shows state after that record.\r\nPrevious/Next page browse 256 rows at a time without changing playback. Playback automatically follows the current record across pages.\r\n\r\n";
        report += comparison.transportRecords ?
            L"This file includes recorded transport traffic, not just lights. Requests, responses and decoded outputs are separate records, not separate physical commands. Only output records change inspector lamp targets; runtime playback consumes the raw input stream.\r\n" :
            L"This file has no recognized transport records. Older logs, including earlier Spike 1 captures, may contain LED outputs only. Missing bus traffic cannot be reconstructed.\r\n";
        report += L"\r\nCoverage is limited to records present in the file; this is not a guarantee of a complete physical bus capture.\r\nLights + unknown hides only confirmed non-light commands. Lights only includes confirmed lighting commands and observed lamp output, excluding unknown and shared traffic. Playback still processes hidden records.\r\nNo-op highlighting marks repeated modeled targets or known unimplemented handling; it never treats every empty output as a no-op.\r\n";
        report += L"\r\nModeled fades follow Kiki: linear interpolation at 16 ms/count, including interruptions and retiming repeated active fades. Recorded targets bypass interpolation. Unknown starting levels, missing fade metadata and capture gaps use target fallback, not verified brightness. See Lamp states for every address and its confidence; Command coverage summarizes every recorded opcode. Unknown effect selectors do not create invented animations.";
    } else {
        const auto &p = comparison.packets[cursor - 1];
        report = led_replay::commandSummary(p, cursor - 1) + L"\r\n" + led_replay::frameExplanation(p) + L"\r\n" + led_replay::commandStatus(p) +
            L"\r\nSource line " + std::to_wstring(p.lineNumber) + L"  Destination " + std::to_wstring(p.slot) +
            L"\r\nCaptured targets: " + std::to_wstring(p.captured.size()) +
            L"  Current targets: " + std::to_wstring(p.current.size()) + L"\r\n";
        if (!led_replay::matchesTrafficFilter(p, trafficFilter))
            report = L"Current record is hidden by the lighting filter. Forward/Back selects a visible record.\r\n\r\n" + report;
        if (p.stage == L"output" && !p.optionalMaskValid)
            report += L"Optional-board settings not captured; current decoder uses profile defaults.\r\n";
        if (p.processingDisabled) report += L"Capture had lamp processing disabled.\r\n";
        if (!p.stateComplete) report += L"Sequence contains missing evidence; displayed levels are last known targets.\r\n";
        if (!p.decodeError.empty()) report += p.decodeError + L"\r\n";
        report += L"\r\nRaw record:\r\n" + p.rawLine + L"\r\n\r\n";
        const auto append = [&](const auto &events, const wchar_t *label) {
            for (const auto &e : events) {
                report += label + detail::eventText(e);
                if (e.fadeKnown) report += L" fade=" + std::to_wstring(e.fade) + L" count=" + std::to_wstring(e.fadeTime);
                report += L"\r\n";
            }
        };
        append(p.captured, L"Captured: ");
        append(p.current, L"Current: ");
    }
    report = (runtimeRendering ? runtimeReport() : L"PROTOCOL INSPECTOR\r\n") + report;
    SetWindowTextW(GetDlgItem(window, detail::IdReport), report.c_str());
}

}  // namespace kiki::native::led_replay_window
