#include "WorkspaceWindowOperations.h"
#include "app/UiStageTiming.h"
#include "modules/game_library/workbench/ToolkitPlacement.h"
#include "modules/workspace/presentation/ToolkitButtonPress.h"

namespace kiki::native::workspace {

Context *Windows::Impl::context(Kind kind) {
    return &contexts[static_cast<size_t>(kind)];
}

std::wstring Windows::Impl::placementScope(Kind kind) const {
    return kind == Kind::Rom || kind == Kind::SecondDisplay ? scope : L"global";
}

void Windows::Impl::logLine(const std::wstring &line) {
    if (log) log->write(L"[workspace] " + line);
}

bool Windows::Impl::isPinned(const Context *context) const {
    return context && tool_chrome::pinned(context->window);
}

void Windows::Impl::syncPinnedUi(Context *context) {
    if (!context || !context->window) return;
    tool_chrome::syncAlwaysOnTopMenuItem(context->window);
    if (!usesNativeFrame(context->kind))
        InvalidateRect(GetDlgItem(context->window, IdWindowPin), nullptr,
                       FALSE);
}

void Windows::Impl::setPinned(Context *context, bool pinned, bool persist) {
    if (!context || !context->window) return;
    context->pinPreferenceExplicit = true;
    tool_chrome::setPinned(context->window, pinned);
    syncPinnedUi(context);
    if (persist) savePlacement(context);
}

static const wchar_t *placementKey(const Context *context) {
    if (context->kind != Kind::Palette) return windowKey(context->kind);
    return context->paletteCollapsed ? L"palette_icons" : L"palette_grid";
}

static void sizePaletteAtAnchor(HWND window, toolkit_layout::Metrics m) {
    RECT rect{};
    GetWindowRect(window, &rect);
    const int width = scaled(window, m.width), height = scaled(window, m.height);
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const auto &area = monitor.rcWork;
        rect.left = std::max(area.left, std::min(rect.left, area.right - width));
        rect.top = std::max(area.top, std::min(rect.top, area.bottom - height));
    }
    SetWindowPos(window, nullptr, rect.left, rect.top, width, height, SWP_NOACTIVATE | SWP_NOZORDER);
}

void Windows::Impl::savePlacement(Context *context) {
    if (!context || !context->window || !paths) return;
    if (context->kind == Kind::Rom && settings &&
        !settings->rememberRomPlacement)
        return;
    tool_placement::save(context->window, *paths,
                         placementScope(context->kind),
                         placementKey(context),
                         context->kind == Kind::Rom ||
                             context->pinPreferenceExplicit);
}

void Windows::Impl::applyPlacement(Context *context, int defaultWidth,
                                   int defaultHeight, int cascade,
                                   Presentation presentation) {
    tool_placement::Defaults defaults;
    defaults.restoreMaximized = presentation == Presentation::Interactive;
    defaults.width = defaultWidth;
    defaults.height = defaultHeight;
    defaults.cascade = cascade;
    defaults.minimumWidth = context->kind == Kind::Palette
                                ? toolkit_layout::metrics(context->paletteCollapsed).width :
                            (context->kind == Kind::Switches || context->kind == Kind::Playtests) ? 720 : 420;
    defaults.minimumHeight = context->kind == Kind::Palette
                                 ? toolkit_layout::metrics(context->paletteCollapsed).height :
                             context->kind == Kind::Playtests ? 540 :
                             context->kind == Kind::Switches ? 440 : 280;
    const bool restoreSaved = context->kind != Kind::Rom || !settings ||
                              settings->rememberRomPlacement;
    if (restoreSaved &&
        tool_placement::restore(context->window, *paths,
                                placementScope(context->kind),
                                placementKey(context), defaults,
                                false,
                                &context->pinPreferenceExplicit))
        return;
    // Reuse the previous Toolkit location and pin, without importing its larger size.
    if (context->kind == Kind::Palette &&
        tool_placement::restore(context->window, *paths, L"global", windowKey(Kind::Palette),
                                defaults, false, &context->pinPreferenceExplicit)) {
        if (defaults.restoreMaximized && IsZoomed(context->window))
            ShowWindow(context->window, SW_RESTORE);
        sizePaletteAtAnchor(context->window, toolkit_layout::metrics(context->paletteCollapsed));
        return;
    }
    tool_placement::placeDefault(context->window, defaults);
}

void togglePaletteMode(Context *context) {
    auto *owner = context->owner;
    const bool collapsed = !context->paletteCollapsed;
    std::wstring error;
    if (!owner->paths || !workbench::saveToolkitCollapsed(*owner->paths, collapsed, &error)) {
        notice::show(context->window, error.c_str(), L"Toolkit preference was not saved", MB_OK | MB_ICONWARNING);
        return;
    }
    const bool pinned = owner->isPinned(context);
    owner->savePlacement(context);
    if (IsZoomed(context->window)) ShowWindow(context->window, SW_RESTORE);
    context->paletteCollapsed = collapsed;
    if (owner->settings) owner->settings->toolkitCollapsed = collapsed;
    updatePaletteSession(context);
    const auto m = toolkit_layout::metrics(collapsed);
    tool_placement::Defaults defaults;
    defaults.minimumWidth = m.width;
    defaults.minimumHeight = m.height;
    if (!tool_placement::restore(context->window, *owner->paths, L"global",
                                 placementKey(context), defaults, false, nullptr))
        sizePaletteAtAnchor(context->window, m);
    // A pin change applies to both sizes, even when the other rectangle is older.
    tool_chrome::setPinned(context->window, pinned);
    owner->syncPinnedUi(context);
    layout(context);
    RedrawWindow(context->window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    owner->savePlacement(context);
}

HWND Windows::Impl::create(Kind kind, Presentation presentation) {
    Context *context = this->context(kind);
    if (context->window) return context->window;
    UiStageTiming timing(log, launchSettings);
    if (kind == Kind::Palette)
        context->paletteCollapsed = settings && settings->toolkitCollapsed;
    DWORD romStyle = WS_OVERLAPPEDWINDOW;
    if (kind == Kind::Rom && settings) {
        if (settings->romPresentation == L"borderless")
            romStyle = WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX |
                       WS_MAXIMIZEBOX;
        else if (settings->romPresentation == L"fullscreen" ||
                 settings->romPresentation == L"borderless-fullscreen")
            romStyle = WS_POPUP;
        else if (settings->romPresentation == L"specific-size")
            romStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU |
                       WS_MINIMIZEBOX;
    }
    const std::wstring title = workspace_title::taskbarTitle(
        windowRole(kind), gameTitle);
    context->window = usesNativeFrame(kind)
        ? CreateWindowExW(0, kClassName, title.c_str(), romStyle | WS_CLIPCHILDREN,
                          CW_USEDEFAULT, CW_USEDEFAULT, 800, 520, nullptr,
                          nullptr, instance, context)
        : tool_chrome::createTopLevelWindow(
              instance, kClassName, title.c_str(), 800, 520, context, false);
    if (!context->window) return nullptr;
    timing.mark(L"create-window");
    if (usesNativeFrame(kind))
        custom_window_chrome::setNativeTitle(context->window, title.c_str());
    const bool portrait = kind == Kind::SecondDisplay && !liveTopperReady &&
                          secondDisplayRotation(context) % 180;
    const int width = portrait ? 440 : kind == Kind::Palette ? toolkit_layout::metrics(context->paletteCollapsed).width :
        kind == Kind::Rom && settings ? settings->romWidth : 720;
    const int height = portrait ? 720 : kind == Kind::Palette ? toolkit_layout::metrics(context->paletteCollapsed).height :
        kind == Kind::Rom && settings ? settings->romHeight :
        kind == Kind::Playtests ? 620 : 440;
    applyPlacement(context, width, height, static_cast<int>(kind), presentation);
    timing.mark(L"restore-window-placement");
    syncPinnedUi(context);
    if (presentation == Presentation::Deferred) return context->window;
    if (kind == Kind::Rom && settings &&
        (settings->romPresentation == L"fullscreen" ||
         settings->romPresentation == L"borderless-fullscreen")) {
        HMONITOR monitor = MonitorFromWindow(context->window,
                                              MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(monitor, &info))
            SetWindowPos(context->window,
                         settings->romPresentation == L"fullscreen"
                             ? HWND_TOPMOST : HWND_NOTOPMOST,
                         info.rcMonitor.left, info.rcMonitor.top,
                         info.rcMonitor.right - info.rcMonitor.left,
                         info.rcMonitor.bottom - info.rcMonitor.top,
                         SWP_SHOWWINDOW);
    }
    ShowWindow(context->window, SW_SHOWNORMAL);
    if (kind != Kind::Rom) UpdateWindow(context->window);
    timing.mark(L"show-window");
    return context->window;
}

void bringToFront(HWND window) {
    if (!window) return;
    if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
    SetForegroundWindow(window);
}

HWND Windows::Impl::foregroundAtPress() const {
    const HWND current = GetForegroundWindow();
    const HWND palette = contexts[static_cast<size_t>(Kind::Palette)].window;
    if (current && (current == mainWindow || current == palette))
        return activatedFrom;
    return current;
}

bool Windows::Impl::wasForeground(HWND window) const {
    return window && window == foregroundAtPress();
}

bool Windows::Impl::secondScreenAvailable() const {
    return runtime && runtime->running() &&
           (liveTopperReady || runtime->secondaryDisplaySnapshot() != nullptr);
}

void Windows::Impl::toggle(Kind kind) {
    if (kind == Kind::Switches || kind == Kind::Devices || kind == Kind::Lights || kind == Kind::Mechanisms) {
        toggleLayoutEditor(context(kind), kind == Kind::Switches ? L"matrix" : kind == Kind::Devices ? L"devices" :
            kind == Kind::Lights ? L"lights" : L"mechanisms");
        return;
    }
    Context *context = this->context(kind);
    const bool visible = context->window && IsWindowVisible(context->window);
    // The launchpad's Toolkit button reads "Hide Toolkit" while the Toolkit
    // is open, so it keeps its plain show-or-hide meaning. Every tool window
    // follows the Toolkit press rule instead, so a press finds a buried
    // window rather than hiding it.
    const bool foreground =
        kind == Kind::Palette || wasForeground(context->window);
    switch (toolkit_button::press(1, visible, foreground)) {
        case toolkit_button::Press::Hide:
            savePlacement(context);
            ShowWindow(context->window, SW_HIDE);
            return;
        case toolkit_button::Press::BringToFront:
            bringToFront(context->window);
            return;
        case toolkit_button::Press::Show:
        case toolkit_button::Press::ToggleGroup:
            break;
    }
    HWND window = create(kind);
    if (window) {
        ShowWindow(window, SW_SHOWNORMAL);
        SetForegroundWindow(window);
    }
}

// Automatic companions must leave keyboard focus with the player. Place and
// pin a new window before its first show. Reuse a visible one without raising it.
void Windows::Impl::showAutomatically(Kind kind, bool pinByDefault) {
    HWND window = create(kind, Presentation::Deferred);
    if (!window) return;
    auto *tool = context(kind);
    if (pinByDefault && !tool->pinPreferenceExplicit) setPinned(tool, true);
    if (!IsWindowVisible(window) || IsIconic(window))
        ShowWindow(window, SW_SHOWNOACTIVATE);
}

void Windows::Impl::show(Kind kind) {
    if (kind == Kind::Switches || kind == Kind::Devices || kind == Kind::Lights || kind == Kind::Mechanisms) {
        openLayoutEditor(context(kind), kind == Kind::Switches ? L"matrix" : kind == Kind::Devices ? L"devices" :
            kind == Kind::Lights ? L"lights" : L"mechanisms");
        return;
    }
    HWND window = create(kind);
    if (window) {
        ShowWindow(window, SW_SHOWNORMAL);
        SetForegroundWindow(window);
    }
}

}  // namespace kiki::native::workspace
