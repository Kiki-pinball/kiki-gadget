#include "LaunchpadStyle.h"
#include "platform/windows/style/ControlSurface.h"
#include "modules/launchpad/dashboard/GameCardActions.h"
#include "modules/game_library/workbench/NewerTable.h"
#include "modules/updates/availability/UpdateBadge.h"
#include "platform/windows/style/Style.h"
#include "platform/windows/style/SpecialtyColors.h"
#include "platform/windows/style/SemanticColors.h"

#include "modules/launchpad/notes/GameNotes.h"
#include "../platform/windows/FittedText.h"

namespace ui_style = kiki::native::ui_style;

namespace kiki::gadget_app {

// The selected-game panel: the game's cover art fills the background, the full
// game name and details read over dark rounded backings (the same styling the
// library cards use), and the Run ROM / Configure VPX buttons sit at the
// bottom (positioned into the panel by the layout).
void drawGameCard(const DRAWITEMSTRUCT *item) {
    const bool focused = (item->itemState & ODS_FOCUS) != 0;
    const UINT dpi = GetDpiForWindow(item->hwndItem);
    auto *state = reinterpret_cast<AppState *>(
        GetWindowLongPtrW(GetParent(item->hwndItem), GWLP_USERDATA));
    const auto colors = launchpadColors(state);
    RECT card = item->rcItem;
    const int radius = dpiPixels(dpi, ui_style::card::heroCorner);

    const kiki::native::TableEntry *selectedGame =
        state ? selectedSimpleTable(state) : nullptr;
    const kiki::launchpad::dashboard::PresentedItem *presentation =
        state ? dashboardPresentation(state, selectedSimpleTableIndex(state))
              : nullptr;

    const bool mixed = libraryHasVpxTables(state);
    const bool ready = state && selectedGame && selectedGameReady(state);
    const int border = ready ? dpiPixels(dpi, 2) : 1;
    const auto edge = ready ? native::tool_theme::blendColor(colors.line, colors.green, 35, 100) : colors.line;
    ui_style::drawPanel(item->hDC, card, dpi, colors.well, colors.group, edge, radius, border);
    // Keep the image inside the antialiased border, including partially visible rows.
    const int saved = SaveDC(item->hDC);
    const int inner = std::max(1, radius - 2*border);
    HRGN clip = CreateRoundRectRgn(card.left + border, card.top + border, card.right - border + 1,
                                   card.bottom - border + 1, inner, inner);
    ExtSelectClipRgn(item->hDC, clip, RGN_AND);
    bool artwork = false;
    if (state && presentation && !presentation->artworkPath.empty()) {
        artwork = state->dashboardArtwork.drawCoverImage(item->hDC, card, presentation->artworkPath);
        if (state->dashboardArtwork.busy()) usePollTimerIntervalAppropriateForVisibleWork(state);
    }
    RestoreDC(item->hDC, saved);
    DeleteObject(clip);

    SetBkMode(item->hDC, TRANSPARENT);
    const int pad = dpiPixels(dpi, 20);
    RECT area = card;
    area.left += pad;
    area.right -= pad;

    const auto *note = state
        ? applicableGameNote(state, state->selectedGameProfileId) : nullptr;
    const auto heading = kiki::native::game_card_actions::heading(
        dpiLogical(dpi, card.bottom - card.top), note != nullptr);
    // Short windows reserve room for actions, then fit the title above them.
    // Detailed paths return as soon as there is room for a separate backing.
    const std::wstring name = state && selectedGame
        ? selectedDashboardDisplayName(state)
        : std::wstring(L"No game selected");
    RECT topBlock{card.left + pad - dpiPixels(dpi, 6), card.top + pad,
                  card.right - pad + dpiPixels(dpi, 6),
                  card.top + pad + dpiPixels(dpi, heading.height)};
    if (artwork) drawTableTitleBackground(item->hDC, topBlock, dpiPixels(dpi, 12));
    RECT headingRect = area;
    headingRect.top = card.top + pad + dpiPixels(dpi, 8);
    headingRect.bottom = headingRect.top + dpiPixels(dpi, 16);
    SelectObject(item->hDC, state && state->smallFont
                                ? state->smallFont
                                : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(item->hDC, colors.muted);
    if (selectedGame) {
        headingRect.right -= dpiPixels(dpi,72);
    }
    if (heading.showLabel && mixed && selectedGame) {
        const auto requirement = selectedGame->pinMameRom.requirement;
        const int width = std::min(static_cast<int>(headingRect.right-headingRect.left),
            tableIntegrationBadgeWidth(item->hDC, state->smallFont, dpi, selectedGame->integration, requirement));
        RECT badge{headingRect.right - width, headingRect.top - dpiPixels(dpi, 1),
                   headingRect.right, headingRect.bottom + dpiPixels(dpi, 1)};
        drawTableIntegrationBadge(item->hDC, badge, dpi, state->smallFont, selectedGame->integration, requirement);
        headingRect.right = badge.left - dpiPixels(dpi, 8);
    }
    if (heading.showLabel && headingRect.right-headingRect.left >= dpiPixels(dpi, 100)) DrawTextW(item->hDC, L"SELECTED GAME", -1, &headingRect,
              DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
    RECT nameRect = area;
    nameRect.top = heading.showLabel ? headingRect.bottom + dpiPixels(dpi, 2)
                                     : topBlock.top + dpiPixels(dpi, 4);
    if (selectedGame && !heading.showLabel) nameRect.right -= dpiPixels(dpi, 72);
    nameRect.bottom = topBlock.bottom - dpiPixels(dpi, 8);
    SelectObject(item->hDC, state && state->cardTitleFont
                                ? state->cardTitleFont
                                : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(item->hDC, colors.text);
    kiki::native::drawFittedText(item->hDC,
        reinterpret_cast<HFONT>(GetCurrentObject(item->hDC, OBJ_FONT)),
        name, nameRect, false);

    // Bottom: ROM + table on a dark backing, above the action buttons.
    const std::wstring tablePath = selectedGame
        ? selectedTableFile(state, *selectedGame) : std::wstring();
    // Reserve the same media, utility, editor and launch rows as the controls.
    const int buttonBand = dpiPixels(dpi, kiki::native::game_card_actions::bandHeight);
    if (heading.showDetails) {
        const auto *selection = state && selectedGame ? gameSelection(state, *selectedGame, false) : nullptr;
        const std::wstring selectionMode = state && selectedGame
            ? kiki::native::workbench::tableSelectionMode(selection && selection->manualTableSelection,
                                                         state->workbench.newerTablePreference)
            : L"Not selected";
        const int detailLines = note ? 4 : 3;
        RECT detailBlock{card.left + pad - dpiPixels(dpi, 6),
                         card.bottom - buttonBand - dpiPixels(dpi, 14 + 20 * detailLines),
                         card.right - pad + dpiPixels(dpi, 6),
                         card.bottom - buttonBand};
        if (artwork) drawTableTitleBackground(item->hDC, detailBlock, dpiPixels(dpi, 12));
        const std::wstring lines[] = {
            L"ROM  ·  " + romDetail(state, selectedGame, false).text,
            L"Table  ·  " +
                (tablePath.empty() ? std::wstring(L"None")
                                  : kiki::launchpad::dashboard::selectedPathName(tablePath)),
            L"Table selection: " + selectionMode};
        SelectObject(item->hDC, state && state->smallFont
                                    ? state->smallFont
                                    : GetStockObject(DEFAULT_GUI_FONT));
        SetTextColor(item->hDC, colors.muted);
        for (int index = 0; index < 3; ++index) {
            RECT lineRect = area;
            lineRect.top =
                detailBlock.top + dpiPixels(dpi, 9) + index * dpiPixels(dpi, 20);
            lineRect.bottom = lineRect.top + dpiPixels(dpi, 18);
            DrawTextW(item->hDC, lines[index].c_str(), -1, &lineRect,
                      DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        if (note) {
            RECT noteRect = area;
            noteRect.top = detailBlock.top + dpiPixels(dpi, 9 + 60);
            noteRect.bottom = noteRect.top + dpiPixels(dpi, 18);
            SetTextColor(item->hDC,
                         note->tone == kiki::native::game_notes::Tone::Caution
                             ? ui_style::color::warning : ui_style::card::infoText);
            /* Only the note's title fits the card; the full text is the card that
             * pops when the ROM starts. The prefix says what kind of note it is. */
            const std::wstring noteLine =
                (note->tone == kiki::native::game_notes::Tone::Caution
                     ? L"Heads up  ·  "
                     : L"Note  ·  ") +
                note->title;
            DrawTextW(item->hDC, noteLine.c_str(), -1, &noteRect,
                      DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }

    } // Detailed paths are hidden only when they would overlap the title.

    if (state && !state->vpxNextStepMessage.empty()) {
        const auto actions = kiki::native::game_card_actions::layout(0,
            dpiLogical(dpi, card.bottom), dpiLogical(dpi, card.right - card.left));
        const auto &next = actions.nextStep;
        RECT message{card.left + dpiPixels(dpi, next.x), dpiPixels(dpi, next.y),
                     card.left + dpiPixels(dpi, next.x + next.width), dpiPixels(dpi, next.y + next.height)};
        drawTableTitleBackground(item->hDC, message, dpiPixels(dpi, 6));
        SelectObject(item->hDC, state->smallFont);
        SetTextColor(item->hDC, colors.text);
        DrawTextW(item->hDC, state->vpxNextStepMessage.c_str(), -1, &message,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    }

    if (focused) {
        RECT focus = card;
        InflateRect(&focus, -3, -3);
        DrawFocusRect(item->hDC, &focus);
    }
}

}  // namespace kiki::gadget_app
