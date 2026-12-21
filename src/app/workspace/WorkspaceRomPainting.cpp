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
        context->rotatedSource.reset();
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
    context->rotatedSource.reset();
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

FramePaint paintRom(Context *context, HDC device, const RECT &bounds) {
    FillRect(device, &bounds,
             reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    RECT client = bounds;
    client.bottom = std::max<LONG>(1, bounds.bottom - context->romControlsHeight);
    const auto frame = context->owner->runtime
        ? context->owner->runtime->displaySnapshot() : nullptr;
    if (frame && !completeFrame(*frame)) return FramePaint::Failed;
    const bool hasFrame = bool(frame);
    // Use the observer's cache. Painting must not claim the runtime status
    // lane while the startup observer or the diagnostics tools are reading it.
    const bool running = context->owner->runtime && context->owner->runtime->observedRunning();
    if (hasFrame) {
        if (!paintRomFrame(device, client, frame->bgra.data(),
                           frame->width, frame->height)) return FramePaint::Failed;
    } else if ((context->owner->playtestGameStarting && context->owner->playtestGameStarting()) ||
               running) {
        paintLoadingBanner(device, client);
    } else {
        displayPlaceholder(context, device, client, false);
    }
    if (running && (!context->owner->settings || context->owner->settings->showFps)) {
        const RuntimeDisplayRates rates =
            context->owner->runtime->displayRates();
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
        RECT panel{scaled(context->window, 12), scaled(context->window, 12),
                   std::min<LONG>(client.right - scaled(context->window, 12),
                                  scaled(context->window, 290)),
                   scaled(context->window, 64)};
        const auto theme = toolTheme(context);
        ui_style::fillSurface(device, panel, theme.well, theme.edge,
                              scaled(context->window, 2 * ui_style::surface_style::launchpad::compactCorner));
        SetBkMode(device, TRANSPARENT);
        SetTextColor(device, theme.text);
        HFONT font = ui_style::createPixelFont(-scaled(context->window, ui_style::font::codePixels), FW_SEMIBOLD, ui_style::font::fixedFace);
        HGDIOBJ oldFont = SelectObject(device, font);
        RECT line = panel;
        InflateRect(&line, -scaled(context->window, 12),
                    -scaled(context->window, 5));
        line.bottom = line.top + scaled(context->window, 23);
        DrawTextW(device, first.c_str(), -1, &line,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        OffsetRect(&line, 0, scaled(context->window, 21));
        DrawTextW(device, second.c_str(), -1, &line,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(device, oldFont);
        DeleteObject(font);
    }
    if (hasFrame) {
        const auto banner = context->owner->runtime->startupBanner();
        if (banner != startup::Banner::Initializing) return FramePaint::Ready;
        RECT display = client;
        const double scale = std::min(double(client.right - client.left) / frame->width,
                                      double(client.bottom - client.top) / frame->height);
        const LONG width = static_cast<LONG>(frame->width * scale);
        const LONG height = static_cast<LONG>(frame->height * scale);
        display.left += ((client.right - client.left) - width) / 2;
        display.top += ((client.bottom - client.top) - height) / 2;
        display.right = display.left + width; display.bottom = display.top + height;
        paintStartupBanner(device, display, banner);
    }
    return hasFrame ? FramePaint::Ready : FramePaint::Placeholder;
}

// Presentation rotation belongs to this window. Preserve the original source
// for other consumers, including VPX table surfaces.
FramePaint paintSecondDisplay(Context *context, HDC device, const RECT &bounds) {
    RECT client = bounds;
    FillRect(device, &client,
             reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    const auto frame = context->owner->runtime
        ? context->owner->runtime->secondaryDisplaySnapshot() : nullptr;
    const auto &topper = context->owner->liveTopper;
    const bool running = context->owner->runtime && context->owner->runtime->observedRunning();
    if (!context->owner->bareScreen && topper && topper->ready() && running) {
        if (!topper->paint(device, bounds, client)) return FramePaint::Failed;
        if (topper->dnd || !frame) return FramePaint::Ready;
        FillRect(device, &client, reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
    }
    if (frame && !completeFrame(*frame)) return FramePaint::Failed;
    const bool hasFrame = bool(frame);
    if (hasFrame) {
        const unsigned rotation = secondDisplayRotation(context);
        if (!rotation) {
            if (!paintRomFrame(device, client, frame->bgra.data(), frame->width, frame->height))
                return FramePaint::Failed;
        } else {
            if (context->rotatedSource != frame || context->appliedRotation != rotation) {
                rotateRomFrame(frame->bgra, frame->width, frame->height, rotation, context->rotatedPixels);
                context->rotatedSource = frame; context->appliedRotation = rotation;
            }
            if (context->rotatedPixels.empty() ||
                !paintRomFrame(device, client, context->rotatedPixels.data(),
                               rotation % 180 ? frame->height : frame->width,
                               rotation % 180 ? frame->width : frame->height))
                return FramePaint::Failed;
        }
    } else if ((context->owner->playtestGameStarting && context->owner->playtestGameStarting()) ||
               running) {
        paintLoadingBanner(device, client);
    } else {
        displayPlaceholder(context, device, client, true);
    }
    return hasFrame ? FramePaint::Ready : FramePaint::Placeholder;
}

}  // namespace kiki::native::workspace
