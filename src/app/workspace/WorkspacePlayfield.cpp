#include "WorkspaceWindowOperations.h"
#include "modules/game_library/playfield/PlayfieldLayoutSerialization.h"
#include "modules/diagnostics/led_replay/LedReplay.h"
#include "modules/workspace/tooling/PlayfieldBundleLayouts.h"
#include "platform/windows/GdiplusImageFromBytes.h"

namespace kiki::native::workspace {
namespace {

namespace pb = kiki::native::playfield_bundles;

constexpr wchar_t kBuiltInSource[] = L"built-in firmware layout ";

}  // namespace

RECT playfieldCanvas(Context *context) {
    RECT client{};
    GetClientRect(context->window, &client);
    const int margin = scaled(context->window, 14);
    const int top = toolHeaderHeight(context->window) + scaled(
        context->window,
        context->kind == Kind::Switches ? 150 :
        context->kind == Kind::Topper ? 112 : 44);
    RECT available{margin, top, client.right - margin,
                   client.bottom - margin - scaled(context->window, 46)};
    if (!context->playfieldImage ||
        context->playfieldImage->GetLastStatus() != Gdiplus::Ok)
        return available;
    const double imageWidth = context->playfieldImage->GetWidth();
    const double imageHeight = context->playfieldImage->GetHeight();
    const double availableWidth = std::max<LONG>(1, available.right - available.left);
    const double availableHeight = std::max<LONG>(1, available.bottom - available.top);
    const double ratio = std::min(availableWidth / imageWidth,
                                  availableHeight / imageHeight);
    const int width = std::max(1, static_cast<int>(imageWidth * ratio));
    const int height = std::max(1, static_cast<int>(imageHeight * ratio));
    const int x = available.left +
                  (static_cast<int>(availableWidth) - width) / 2;
    const int y = available.top +
                  (static_cast<int>(availableHeight) - height) / 2;
    return {x, y, x + width, y + height};
}

static bool gameHasExpressionLighting(const LayoutSource &source, const std::wstring &profile,
                                      const std::wstring &directory, const std::wstring &title,
                                      const std::atomic<bool> &cancel) {
    playfield::Layout layout;
    std::wstring ignored;
    const auto model = pb::modelForProfile(profile);
    if (!model.empty() && !cancel.load()) {
        // Only the overlay images determine availability. Skip inventory and
        // source metadata until a tool needs a fully mapped playfield.
        std::string bytes;
        if (source.open()->read(model, "layout.json", &bytes))
            return playfield::loadLayoutText(bytes, &layout, &ignored) &&
                   playfield::expressionOverlayIndex(layout) >= 0;
    }
    if (!cancel.load() && !directory.empty()) {
        std::wstring path;
        if (!playfield::loadForTable(directory, &layout, &path, &ignored)) return false;
        if (!path.empty()) return playfield::expressionOverlayIndex(layout) >= 0;
    }
    return !cancel.load() && playfield::loadBuiltInForTable(title, &layout, nullptr, &ignored) &&
           playfield::expressionOverlayIndex(layout) >= 0;
}

void updatePaletteGame(Context *context) {
    auto *owner = context->owner;
    SetWindowTextW(GetDlgItem(context->window, IdPaletteGame), owner->gameTitle.c_str());
    if (!owner->expressionRequested)
        ShowWindow(GetDlgItem(context->window, IdPaletteExpression), SW_HIDE);
    layout(context);
    if (!owner->spikeGame || owner->expressionRequested) return;
    owner->expressionRequested = true;
    owner->expressionLookup.request([source = LayoutSource(*owner), profile = owner->playfieldSettings.profileId,
                                     directory = owner->tableDirectory, title = owner->gameTitle,
                                     debug = owner->launchSettings && owner->launchSettings->debugLogs](const auto &cancel) {
        const auto started = debug ? GetTickCount64() : 0;
        const bool available = gameHasExpressionLighting(source, profile, directory, title, cancel);
        return Windows::Impl::ExpressionResult{available, debug ? GetTickCount64() - started : 0};
    });
}

void loadPlayfield(Context *context) {
    if (!context || (!usesPlayfieldView(context->kind) &&
                     context->kind != Kind::Topper &&
                     context->kind != Kind::Expression)) return;
    context->playfieldLayout = {};
    context->playfieldSource.clear();
    context->playfieldError.clear();
    context->playfieldImage.reset();
    context->selectedMarker.clear();
    if (context->kind == Kind::Expression && !context->owner->spikeGame) {
        ShowWindow(context->window, SW_HIDE);
        return;
    }
    // A model's playfield bundle comes first: every bundled game gets its
    // layout this way, keyed by the running profile. The title lookup
    // below covers a selection without a profile.
    bool fromBundle = false;
    std::string bundlePlatform;
    if (context->playfieldSource.empty() && context->playfieldError.empty() &&
        !context->owner->playfieldSettings.profileId.empty()) {
        std::wstring profile;
        const auto provider = LayoutSource(*context->owner).open();
        if (pb::loadLayoutForProfile(*provider,
                                     context->owner->playfieldSettings.profileId,
                                     &context->playfieldLayout, &profile,
                                     &context->playfieldError, &bundlePlatform)) {
            context->playfieldSource = kBuiltInSource + profile;
            fromBundle = true;
        }
    }
    if (!fromBundle && context->playfieldError.empty() &&
        !context->owner->tableDirectory.empty())
        playfield::loadForTable(context->owner->tableDirectory,
                                &context->playfieldLayout,
                                &context->playfieldSource,
                                &context->playfieldError);
    if (context->playfieldSource.empty() && context->playfieldError.empty()) {
        std::wstring profile;
        if (playfield::loadBuiltInForTable(context->owner->gameTitle,
                                            &context->playfieldLayout,
                                            &profile,
                                            &context->playfieldError))
            context->playfieldSource = kBuiltInSource + profile;
        if (!context->owner->playfieldSettings.profileId.empty() &&
            profile != context->owner->playfieldSettings.profileId) {
            context->playfieldLayout = {};
            context->playfieldSource.clear();
            context->playfieldError.clear();
        }
    }
    // Firmware is a fallback for games without an editor bundle. Never
    // overwrite an authored bundle with service-menu coordinates.
    if (!fromBundle && (context->playfieldSource.empty() ||
         context->playfieldSource.find(L"built-in firmware layout ") == 0) &&
        bundlePlatform != "spike1" &&
        context->playfieldError.empty() &&
        !context->owner->playfieldSettings.profileId.empty() &&
        !regularFile(playfield::imagePath(context->owner->tableDirectory))) {
        const auto &settings = context->owner->playfieldSettings;
        led_replay::RuntimeDecoder decoder;
        std::vector<led_replay::LampInfo> inventory;
        std::wstring error;
        const auto runtimePath = context->owner->runtime && context->owner->runtime->running()
            ? context->owner->runtime->runtimePath() : settings.runtimePath;
        if (decoder.open(runtimePath, &error) &&
            decoder.lamps(settings.profileId, &inventory, &error)) {
            std::vector<playfield::FirmwareLamp> lamps;
            for (const auto &lamp : inventory)
                lamps.push_back({lamp.manualId, lamp.slot, lamp.index, lamp.name});
            if (playfield::loadFirmwareForGame(settings.gamePath, settings.profileId,
                                               lamps, &context->playfieldLayout))
                context->playfieldSource = L"selected ROM service-menu layout";
        }
    }
    if (context->kind == Kind::Topper &&
        playfield::topperOverlayIndex(context->playfieldLayout) < 0) {
        playfield::Layout builtIn;
        std::wstring profile;
        std::wstring builtInError;
        if (playfield::loadBuiltInForTable(context->owner->gameTitle,
                                           &builtIn, &profile,
                                           &builtInError) &&
            playfield::topperOverlayIndex(builtIn) >= 0 &&
            (context->owner->playfieldSettings.profileId.empty() ||
             profile == context->owner->playfieldSettings.profileId)) {
            context->playfieldLayout = std::move(builtIn);
            context->playfieldSource =
                L"built-in firmware layout " + profile;
            context->playfieldError.clear();
        }
    }
    if (context->kind == Kind::Topper) {
        const int topper = playfield::topperOverlayIndex(
            context->playfieldLayout);
        if (topper < 0) {
            if (context->playfieldError.empty())
                context->playfieldError =
                    L"This game does not provide a topper layout.";
            if (context->window)
                InvalidateRect(context->window, nullptr, FALSE);
            return;
        }
        const playfield::Overlay &overlay =
            context->playfieldLayout.overlays[static_cast<size_t>(topper)];
        context->playfieldLayout.lamps = overlay.lamps;
        context->playfieldLayout.switches = overlay.switches;
        context->playfieldLayout.drivers = overlay.drivers;
        context->playfieldLayout.servos = overlay.servos;
        context->playfieldLayout.motors = overlay.motors;
        std::wstring image;
        if (!context->owner->playfieldSettings.profileId.empty())
            image = playfield::firmwareArtworkPath(
                context->owner->playfieldSettings.gamePath, overlay.image);
        if (regularFile(image)) {
            auto loaded = std::make_unique<Gdiplus::Image>(image.c_str(), FALSE);
            if (loaded->GetLastStatus() == Gdiplus::Ok)
                context->playfieldImage = std::move(loaded);
            else
                context->playfieldError =
                    L"The topper artwork could not be decoded.";
        }
        if (context->window) InvalidateRect(context->window, nullptr, FALSE);
        return;
    }
    if (context->kind == Kind::Expression) {
        const int expression = playfield::expressionOverlayIndex(
            context->playfieldLayout);
        if (expression < 0) {
            if (context->playfieldError.empty())
                context->playfieldError =
                    L"This game's layout has no expression-lighting surface.";
            if (context->window)
                InvalidateRect(context->window, nullptr, FALSE);
            return;
        }
        const playfield::Overlay &overlay =
            context->playfieldLayout.overlays[static_cast<size_t>(expression)];
        context->playfieldLayout.lamps = overlay.lamps;
        context->playfieldLayout.lampPlacements = overlay.lampPlacements;
        context->playfieldLayout.switches = overlay.switches;
        context->playfieldLayout.drivers = overlay.drivers;
        context->playfieldLayout.servos = overlay.servos;
        context->playfieldLayout.motors = overlay.motors;
        // The bundle's own copy of the surface first; a game without a
        // bundle shows its extracted service-menu image.
        if (fromBundle) {
            const auto provider = bundleProviderForViews(context);
            if (const auto bytes = pb::overlayArtworkForProfile(
                    *provider, context->owner->playfieldSettings.profileId,
                    expression))
                context->playfieldImage = gdiplusImageFromBytes(*bytes);
        }
        if (!context->playfieldImage &&
            !context->owner->playfieldSettings.profileId.empty()) {
            const std::wstring image = playfield::firmwareArtworkPath(
                context->owner->playfieldSettings.gamePath, overlay.image);
            if (regularFile(image)) {
                auto loaded = std::make_unique<Gdiplus::Image>(image.c_str(), FALSE);
                if (loaded->GetLastStatus() == Gdiplus::Ok)
                    context->playfieldImage = std::move(loaded);
                else
                    context->playfieldError =
                        L"The expression-lighting artwork could not be decoded.";
            }
        }
        if (context->window) InvalidateRect(context->window, nullptr, FALSE);
        return;
    }
    if (fromBundle) {
        const auto provider = bundleProviderForViews(context);
        if (const auto bytes = pb::playfieldArtworkForProfile(
                *provider, context->owner->playfieldSettings.profileId))
            context->playfieldImage = gdiplusImageFromBytes(*bytes);
        if (!context->playfieldImage && context->playfieldError.empty())
            context->playfieldError = L"The layout editor's playfield artwork is unavailable.";
        if (context->window) InvalidateRect(context->window, nullptr, FALSE);
        return;
    }
    std::wstring image = playfield::imagePath(context->owner->tableDirectory);
    if (!regularFile(image) && !context->owner->playfieldSettings.profileId.empty() &&
        context->playfieldError.empty())
        image = playfield::firmwareImagePath(
            context->owner->playfieldSettings.gamePath,
            context->owner->playfieldSettings.profileId,
            context->playfieldLayout, &context->playfieldError);
    if (regularFile(image)) {
        auto loaded = std::make_unique<Gdiplus::Image>(image.c_str(), FALSE);
        if (loaded->GetLastStatus() == Gdiplus::Ok)
            context->playfieldImage = std::move(loaded);
        else if (context->playfieldError.empty())
            context->playfieldError = L"playfield.png could not be decoded";
    } else if (context->playfieldSource.find(kBuiltInSource) == 0 &&
               !context->owner->playfieldSettings.profileId.empty()) {
        // No table-local or firmware picture: the bundle's own artwork.
        const auto provider = bundleProviderForViews(context);
        if (const auto bytes = pb::playfieldArtworkForProfile(
                *provider, context->owner->playfieldSettings.profileId)) {
            context->playfieldImage = gdiplusImageFromBytes(*bytes);
            if (!context->playfieldImage && context->playfieldError.empty())
                context->playfieldError =
                    L"The built-in playfield artwork could not be decoded";
        }
    }
    if (context->window) InvalidateRect(context->window, nullptr, FALSE);
}

}  // namespace kiki::native::workspace
