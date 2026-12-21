#include "ShellPaintingDetail.h"
#include "StartupPainting.h"
#include "modules/launchpad/dashboard/LaunchpadDockLayout.h"
#include "modules/launchpad/dashboard/LibraryToolbarLayout.h"
#include "../modules/launchpad/dashboard/GuidedSetupAura.h"
#include "LaunchpadIcon.h"
namespace kiki::gadget_app {
void paintLaunchpadShell(ShellPaintContext *paint) {
    const bool loading = startup_presentation::visible(
        paint->state->startupLoading, paint->state->setupState);
    const auto &colors = paint->colors;
    auto &surface = paint->surface;
    const float headerOffset = static_cast<float>(kiki::launchpad::dashboard::header::layout(static_cast<int>(paint->logicalWidth)).contentOffset);
    const bool landing = !paint->state->libraryAvailable();
    const float headerBottom = 70.0f + (loading || landing ? 0.0f : headerOffset);
    const float footerY = landing ? paint->logicalHeight : paint->logicalHeight - 6.0f;
    const float dockHeight = static_cast<float>(kiki::native::launchpad_dock::height(
        static_cast<int>(paint->logicalWidth), selectedTableUsesKiki(paint->state), paint->state->secondScreenAvailable));
    const float dockY = footerY - 18.0f - dockHeight;
    surface.background(paint->logicalWidth, paint->logicalHeight, colors);
    surface.box(0, 0, paint->logicalWidth, headerBottom - 1, colors.top);
    surface.line(0, headerBottom - 0.5f, paint->logicalWidth, headerBottom - 0.5f, colors.line, 1);

    if (loading) startup_presentation::paintLoading(surface, colors, paint->logicalWidth, paint->logicalHeight);
    else if (landing && paint->state->setupState == SetupReadiness::NeedsSetup) startup_presentation::paintWelcome(surface, colors,
        static_cast<int>(paint->logicalWidth), static_cast<int>(paint->logicalHeight));
    else if (landing) {
        startup_presentation::paintRepair(surface, colors, startup_presentation::repair(
            static_cast<int>(paint->logicalWidth), 70, static_cast<int>(paint->logicalHeight),
            paint->state->setupDetail));
    }

    HWND setupButton = GetDlgItem(paint->state->window, IdSimpleGuidedSetup);
    if (!loading && landing && paint->state->setupState == SetupReadiness::NeedsSetup &&
        !paint->state->vpxSetupRunning.load() &&
        IsWindowVisible(setupButton) && IsWindowEnabled(setupButton) &&
        !highContrastEnabled()) {
        RECT buttonBounds{};
        GetWindowRect(setupButton, &buttonBounds);
        MapWindowPoints(nullptr, paint->state->window,
            reinterpret_cast<POINT *>(&buttonBounds), 2);
        const float scale = 96.0f / paint->state->dpi;
        ID2D1SolidColorBrush *aura = nullptr;
        paint->state->renderTarget->CreateSolidColorBrush(
            surface.color(colors.accent), &aura);
        if (aura) {
            const auto now = GetTickCount64();
            // Soft concentric outlines live entirely outside the button.
            // The button face and label remain steady throughout the pulse.
            for (int ring = kiki::launchpad::dashboard::kGuidedSetupAuraRadius;
                 ring >= 1; --ring) {
                const float spread = static_cast<float>(ring);
                aura->SetOpacity(0.18f * kiki::launchpad::dashboard::guidedSetupAuraOpacity(
                    now, spread - 1.0f));
                const auto outline = D2D1::RoundedRect(
                    D2D1::RectF(buttonBounds.left * scale - spread,
                                buttonBounds.top * scale - spread,
                                buttonBounds.right * scale + spread,
                                buttonBounds.bottom * scale + spread),
                    native::ui_style::surface_style::actionCorner + spread,
                    native::ui_style::surface_style::actionCorner + spread);
                paint->state->renderTarget->DrawRoundedRectangle(outline, aura, 1.5f);
            }
            aura->Release();
        }
    }

    if (paint->state->headerIcon)
        drawLaunchpadIcon(*paint->state->renderTarget, *paint->state->headerIcon.Get());
    surface.text(66, 26, L"Kiki", native::ui_style::surface_style::launchpad::brand, colors.text, true);
    surface.text(67, 49, L"v" + versionText(), 12, colors.muted, false, DWRITE_TEXT_ALIGNMENT_LEADING, 80);
    if (!loading && !landing && paint->state->launchpadPage == LaunchpadPage::Games &&
        !paint->state->workbench.showInstallationInfo) {
        const auto toolbar = kiki::launchpad::dashboard::library_toolbar::layout(
            static_cast<int>(paint->logicalWidth), false);
        if (toolbar.actionsLeft >= 184)
            surface.text(36, toolbar.actionsTop + 22, L"Game library",
                         native::ui_style::surface_style::launchpad::heading, colors.text, true);
    }
    if (!loading && !landing && paint->state->launchpadPage == LaunchpadPage::Games &&
        paint->state->workbench.showInstallationInfo) {
        const auto *selectedGame =
            selectedSimpleTable(paint->state);
        const std::wstring runtimePath =
            paint->state->setupSelections.runtimeWasSelected()
                ? paint->state->setupSelections
                      .selectedRuntimeLibrary
                : paint->state->probe.path;
        const RomDetail rom = romDetail(paint->state, selectedGame, true);
        const std::wstring tablePath = selectedGame
            ? selectedTableFile(paint->state, *selectedGame)
            : std::wstring();
        struct DetailLine {
            std::wstring text;
            bool missing;
        };
        const DetailLine details[] = {
            {L"Gadget  ·  " +
                 paint->state->paths.executable,
             false},
            {L"Visual Pinball  ·  " +
                 (paint->state->setupSelections.vpxWasSelected()
                      ? paint->state->setupSelections.selectedVpxExecutable
                      : std::wstring(L"Not selected")) +
                 (paint->state->selectedVpxRevision
                      ? L" (" + std::to_wstring(paint->state->selectedVpxRevision) + L")"
                      : std::wstring()),
             !paint->state->setupSelections.vpxWasSelected()},
            {L"Runtime  ·  " +
                 (runtimePath.empty()
                      ? std::wstring(L"Not selected")
                      : runtimePath),
             runtimePath.empty()},
            {L"ROM  ·  " + rom.text, rom.missing},
            {L"Table  ·  " +
                 (tablePath.empty() ? std::wstring(L"None")
                                    : tablePath),
             tablePath.empty()},
        };
        RECT client{};
        GetClientRect(paint->state->window, &client);
        const auto toolbar = kiki::launchpad::dashboard::library_toolbar::layout(
            dpiLogical(paint->state->dpi, client.right), true);
        size_t visibleLine = 0;
        for (size_t index = 0; index < std::size(details); ++index) {
            // Only Kiki games run on the Kiki runtime; every table has a ROM line.
            if (selectedGame && selectedGame->integration != TableIntegration::Kiki && index == 2) continue;
            const float top =
                toolbar.informationTop + static_cast<float>(visibleLine++) * 20.0f;
            const auto &detail = details[index];
            surface.text(toolbar.informationLeft, top + 8, detail.text, 12,
                         detail.missing ? colors.text : colors.muted, detail.missing,
                         DWRITE_TEXT_ALIGNMENT_LEADING, toolbar.informationRight - toolbar.informationLeft);
        }
    }

    if (!loading && !landing && paint->state->launchpadPage == LaunchpadPage::Games) {
        surface.box(36, dockY, paint->logicalWidth - 72, dockHeight, colors.well, 15, colors.line);
    }
}
}  // namespace kiki::gadget_app
