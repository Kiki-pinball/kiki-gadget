#include "platform/windows/dialogs/Notice.h"
#include "platform/windows/PopupMenu.h"
#include "WorkspaceWindowOperations.h"
#include "LiveTopper.h"
#include "platform/windows/style/ControlSurface.h"
#include "modules/game_library/IndependentGames.h"
#include "modules/workspace/presentation/RomFramePainting.h"
#include "modules/workspace/presentation/StartupBannerPainting.h"
#include "modules/runtime/sessions/RomLoadingState.h"
#include "platform/windows/style/SpecialtyColors.h"
#include "platform/windows/style/Style.h"

namespace ui_style = kiki::native::ui_style;

namespace kiki::native::workspace {

unsigned secondDisplayRotation(Context *context) {
    const auto &topper = context->owner->liveTopper;
    const bool framed = !context->owner->bareScreen && topper && topper->scene.frame;
    const auto identity = context->owner->scope + L"|" + context->owner->playfieldSettings.profileId +
        (framed ? L"|frame" : L"");
    if (context->rotationScope != identity) {
        const auto *game = game_catalog::findIndependentGame(context->owner->playfieldSettings.profileId);
        const unsigned fallback = framed ? topper->scene.rotation : artwork::venomTopper(context->owner->playfieldSettings.profileId)
            ? 90 : game ? game->secondDisplayRotation : 0;
        context->secondRotation = context->owner->paths
            ? workbench::loadWindowRotation(*context->owner->paths, context->owner->scope, framed ? L"topper-display" : L"second-display", fallback) : fallback;
        context->rotationScope = identity;
    }
    return context->secondRotation;
}

void showSecondDisplayRotationMenu(Context *context, POINT position) {
    const unsigned rotation = secondDisplayRotation(context);
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    const wchar_t *labels[] = {L"Rotation: 0 degrees", L"Rotation: 90 degrees clockwise",
        L"Rotation: 180 degrees", L"Rotation: 270 degrees clockwise"};
    for (unsigned index = 0; index < 4; ++index)
        AppendMenuW(menu, MF_STRING | (rotation == index * 90 ? MF_CHECKED : 0), index + 1, labels[index]);
    const unsigned selected = kiki::native::PopupMenu(
        context->window, menu, toolTheme(context)).choose(position);
    if (!selected || selected > 4) return;
    const unsigned next = (selected - 1) * 90;
    std::wstring error;
    if (context->owner->paths && !workbench::saveWindowRotation(*context->owner->paths,
            context->owner->scope, context->rotationScope.find(L"|frame") != std::wstring::npos ?
                L"topper-display" : L"second-display", next, &error)) {
        kiki::native::notice::show(context->window, error.c_str(), L"Could not save screen rotation", MB_OK | MB_ICONERROR); return;
    }
    context->secondRotation = next;
    InvalidateRect(context->window, nullptr, FALSE);
}

static void displayPlaceholder(Context *context, HDC dc, RECT client, bool secondary) {
    const auto theme = toolTheme(context);
    const auto label = rom_loading::displayPlaceholder(false, false, secondary);
    if (ui_style::drawControl(dc, client, GetDpiForWindow(context->window), theme.well,
        [&](auto &surface, float w, float h) {
            surface.text(w/2, h/2, label, ui_style::surface_style::item, theme.text, false,
                         DWRITE_TEXT_ALIGNMENT_CENTER, w-2*ui_style::space::medium, 12);
        })) return;
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, theme.text);
    DrawTextW(dc, label, -1, &client, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static bool completeFrame(const DisplaySnapshot &frame) {
    return frame.width && frame.height && frame.bgra.size() % 4 == 0 &&
           frame.bgra.size() / 4 == std::uint64_t(frame.width) * frame.height;
}

static void paintRates(HDC device, const RECT &client, const RuntimeDisplayRates &rates,
                       UINT dpi, const ToolTheme &theme) {
    const auto rateText = [](double rate, bool available) {
        wchar_t text[24]{};
        if (available) swprintf_s(text, L"%.1f", rate);
        else wcscpy_s(text, L"--");
        return std::wstring(text);
    };
    const std::wstring first =
        L"SRC  " + rateText(rates.sourceFps, rates.sourceAvailable) +
        L"     HOST  " + rateText(rates.hostFps, rates.hostAvailable);
    const std::wstring second =
        L"RENDER  " + rateText(rates.renderFps, rates.renderAvailable) +
        L"     DRAW  " + rateText(rates.drawFps, rates.drawAvailable);
    RECT panel{dpi_scaling::pixels(dpi, 12), dpi_scaling::pixels(dpi, 12),
               std::min<LONG>(client.right - dpi_scaling::pixels(dpi, 12),
                              dpi_scaling::pixels(dpi, 290)),
               dpi_scaling::pixels(dpi, 64)};
    ui_style::fillSurface(device, panel, theme.well, theme.edge,
                          dpi_scaling::pixels(dpi, 2 * ui_style::surface_style::launchpad::compactCorner));
    SetBkMode(device, TRANSPARENT);
    SetTextColor(device, theme.text);
    HFONT font = ui_style::createPixelFont(-dpi_scaling::pixels(dpi, ui_style::font::codePixels), FW_SEMIBOLD, ui_style::font::fixedFace);
    HGDIOBJ oldFont = SelectObject(device, font);
    RECT line = panel;
    InflateRect(&line, -dpi_scaling::pixels(dpi, 12),
                -dpi_scaling::pixels(dpi, 5));
    line.bottom = line.top + dpi_scaling::pixels(dpi, 23);
    DrawTextW(device, first.c_str(), -1, &line,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    OffsetRect(&line, 0, dpi_scaling::pixels(dpi, 21));
    DrawTextW(device, second.c_str(), -1, &line,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(device, oldFont);
    DeleteObject(font);
}

// Constructed on the UI thread. The presenter owns the scratch bitmap and
// rotation storage and never follows a Context or reads mutable UI settings.
struct LiveDisplay {
    HWND window;
    RECT bounds;
    int controls;
    bool showRates;
    UINT dpi;
    ToolTheme theme;
    unsigned rotation;
    std::shared_ptr<LiveTopper> surround;
    RomBackbuffer buffer;
    std::vector<unsigned char> rotated;

    LiveDisplay(Context *context, RECT area, bool secondary)
        : window(context->window), bounds(area), controls(context->romControlsHeight),
          showRates(!secondary && (!context->owner->settings || context->owner->settings->showFps)),
          dpi(dpi_scaling::forWindow(window)), theme(toolTheme(context)),
          rotation(secondary ? secondDisplayRotation(context) : 0) {
        const auto &topper = context->owner->liveTopper;
        // The static LCD surround is immutable once loaded. Animated chest
        // artwork is driven by lamp data and stays with its UI-side producer.
        if (secondary && !context->owner->bareScreen && topper && !topper->dnd && topper->ready())
            surround = topper;
    }

    bool compose(HDC device, const DisplaySnapshot &frame, const RuntimeDisplayRates &rates,
                 startup::Banner banner) {
        if (!completeFrame(frame)) return false;
        const auto black = reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        FillRect(device, &bounds, black);
        RECT client = bounds;
        client.bottom = std::max<LONG>(1, bounds.bottom - controls);
        if (surround) {
            if (!surround->paint(device, bounds, client)) return false;
            FillRect(device, &client, black);
        }
        const auto *pixels = frame.bgra.data();
        if (rotation) {
            rotateRomFrame(frame.bgra, frame.width, frame.height, rotation, rotated);
            if (rotated.empty()) return false;
            pixels = rotated.data();
        }
        if (!paintRomFrame(device, client, pixels, rotation % 180 ? frame.height : frame.width,
                           rotation % 180 ? frame.width : frame.height)) return false;
        if (showRates) paintRates(device, client, rates, dpi, theme);
        if (banner != startup::Banner::Initializing) return true;
        RECT display = client;
        const double scale = std::min(double(client.right - client.left) / frame.width,
                                      double(client.bottom - client.top) / frame.height);
        const LONG width = static_cast<LONG>(frame.width * scale);
        const LONG height = static_cast<LONG>(frame.height * scale);
        display.left += ((client.right - client.left) - width) / 2;
        display.top += ((client.bottom - client.top) - height) / 2;
        display.right = display.left + width; display.bottom = display.top + height;
        paintStartupBanner(device, display, banner);
        return true;
    }

    bool draw(const DisplaySnapshot &frame, const RuntimeDisplayRates &rates, startup::Banner banner) {
        // Use a common DC only for this draw and release it on the same
        // thread. Never send a synchronous message to the window owner.
        if (!IsWindowVisible(window) || IsIconic(window)) return false;
        HDC device = GetDCEx(window, nullptr, DCX_CACHE | DCX_CLIPCHILDREN | DCX_CLIPSIBLINGS);
        if (!device) return false;
        struct Release {
            HWND window;
            HDC dc;
            ~Release() { ReleaseDC(window, dc); }
        } release{window, device};
        HDC target = buffer.acquire(device, bounds);
        return target && compose(target, frame, rates, banner) &&
               BitBlt(device, 0, 0, bounds.right, bounds.bottom, target, 0, 0, SRCCOPY) && GdiFlush();
    }
};

bool paintDisplayWindow(Context *context, HDC device, const RECT &bounds) {
    auto *owner = context->owner;
    auto *runtime = owner->runtime;
    const bool secondary = context->kind == Kind::SecondDisplay;
    const bool running = runtime && runtime->observedRunning();
    const auto frame = !runtime ? nullptr : secondary
        ? runtime->secondaryDisplaySnapshot() : runtime->displaySnapshot();
    const auto &topper = owner->liveTopper;
    const bool artwork = secondary && running && !owner->bareScreen && topper && topper->ready();
    if (frame && !(artwork && topper->dnd)) {
        auto view = std::make_shared<LiveDisplay>(context, bounds, secondary);
        context->placeholderBackbuffer.reset();
        if (running && runtime->bindDisplay(secondary,
                [view](const DisplaySnapshot &image, const RuntimeDisplayRates &rates,
                       startup::Banner banner) { return view->draw(image, rates, banner); }))
            return true;
        // Keep the window usable if Windows cannot start the presenter.
        HDC target = view->buffer.acquire(device, bounds);
        if (!target || !view->compose(target, *frame, runtime->displayRates(),
                secondary ? startup::Banner::Hidden : runtime->startupBanner())) return false;
        if (!BitBlt(device, 0, 0, bounds.right, bounds.bottom, target, 0, 0, SRCCOPY)) return false;
        if (!secondary) runtime->noteDisplayPainted(frame->sequence);
        return true;
    }

    HDC target = context->placeholderBackbuffer.acquire(device, bounds);
    if (!target) return false;
    FillRect(target, &bounds, reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    RECT client = bounds;
    client.bottom = std::max<LONG>(1, bounds.bottom - context->romControlsHeight);
    if (artwork) {
        if (!topper->paint(target, bounds, client)) return false;
    } else if (running || (owner->playtestGameStarting && owner->playtestGameStarting())) {
        paintLoadingBanner(target, client);
    } else {
        displayPlaceholder(context, target, client, secondary);
    }
    if (!secondary && running && (!owner->settings || owner->settings->showFps))
        paintRates(target, client, runtime->displayRates(), dpi_scaling::forWindow(context->window), toolTheme(context));
    if (!BitBlt(device, 0, 0, bounds.right, bounds.bottom, target, 0, 0, SRCCOPY)) return false;
    if (!secondary && owner->runtimeSessionStartedAt && !owner->firstWindowPaint)
        owner->firstWindowPaint = GetTickCount64();
    return true;
}

}  // namespace kiki::native::workspace
