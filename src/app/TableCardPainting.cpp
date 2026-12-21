#include "LaunchpadStyle.h"
#include "platform/windows/style/ControlSurface.h"
#include "GalleryStatusTooltips.h"
#include "GallerySizing.h"
#include "platform/windows/style/SpecialtyColors.h"
#include "platform/windows/style/SemanticColors.h"
#include "../platform/windows/FittedText.h"
namespace ui_style = kiki::native::ui_style;

namespace kiki::gadget_app {
namespace {
void drawStatusRow(HWND gallery, size_t index, HDC device, AppState *state, const RECT &card, UINT dpi,
    int top, int iconSize, int gap, bool mixed, TableIntegration integration,
    kiki::native::table_script::RomRequirement requirement,
    const kiki::native::game_readiness::State &readiness) {
    const bool kiki = integration == TableIntegration::Kiki;
    const int iconsWidth = kiki ? iconSize * 2 + gap : iconSize;
    const int badgeGap = mixed ? dpiPixels(dpi, 4) : 0;
    const int badgeWidth = mixed ? std::min(
        tableIntegrationBadgeWidth(device, state->smallFont, dpi, integration, requirement),
        std::max(0, static_cast<int>(card.right - card.left) - iconsWidth - badgeGap - dpiPixels(dpi, 8))) : 0;
    int left = (card.left + card.right - iconsWidth - badgeGap - badgeWidth) / 2;
    if (badgeWidth > 0) {
        const int height = std::min(iconSize, dpiPixels(dpi, 18));
        RECT badge{left, top + (iconSize - height) / 2, left + badgeWidth,
                   top + (iconSize + height) / 2};
        drawTableIntegrationBadge(device, badge, dpi, state->smallFont, integration, requirement);
        left = badge.right + badgeGap;
    }
    const auto tooltip = reinterpret_cast<HWND>(GetWindowLongPtrW(gallery, sizeof(LONG_PTR) * 2));
    if (kiki) {
        RECT rom{left, top, left + iconSize, top + iconSize};
        drawRomReadinessIcon(device, rom, readiness.rom);
        RECT romHit{};
        const RECT viewport = galleryViewport(gallery);
        IntersectRect(&romHit, &rom, &viewport);
        gallery_status_tooltips::update(tooltip, gallery, index, true, romHit,
            readiness.rom ? L"ROM ready: the game is available for ROM Test."
                          : L"ROM not ready: select an installed ROM or install a ROM set.");
        left = rom.right + gap;
    } else {
        gallery_status_tooltips::remove(tooltip, gallery, index, true);
    }
    RECT vpx{left, top, left + iconSize, top + iconSize};
    drawVpxReadinessIcon(device, vpx, readiness.vpx);
    const wchar_t *tableTip = readiness.vpx
        ? L"Table ready: the VPX table and its required settings or ROM are available."
        : integration == TableIntegration::Unknown
            ? L"Table not ready: its type is unknown. Choose Table type from the game's menu."
        : readiness.missingSidecar
            ? L"Table not ready: its Kiki INI is missing. Choose Run in VPX to set it up."
        : kiki
            ? L"Table not ready: choose a VPX table and make sure its Kiki INI is configured."
            : L"Table not ready: choose a VPX table and provide its required ROM, if any.";
    RECT vpxHit{};
    const RECT viewport = galleryViewport(gallery);
    IntersectRect(&vpxHit, &vpx, &viewport);
    gallery_status_tooltips::update(tooltip, gallery, index, false, vpxHit, tableTip);
}
} // namespace

void drawTableItem(const DRAWITEMSTRUCT *item) {
    if (item->itemID == static_cast<UINT>(-1)) return;
    const LRESULT labelLength = SendMessageW(
        item->hwndItem, LB_GETTEXTLEN, item->itemID, 0);
    if (labelLength == LB_ERR) return;
    std::wstring label(static_cast<size_t>(labelLength) + 1, L'\0');
    SendMessageW(item->hwndItem, LB_GETTEXT, item->itemID,
                 reinterpret_cast<LPARAM>(label.data()));
    label.resize(static_cast<size_t>(labelLength));
    const bool selected = (item->itemState & ODS_SELECTED) != 0;
    const UINT dpi = GetDpiForWindow(item->hwndItem);
    auto *state = reinterpret_cast<AppState *>(
        GetWindowLongPtrW(GetParent(item->hwndItem), GWLP_USERDATA));
    const auto colors = launchpadColors(state);
    const kiki::native::game_readiness::State readiness =
        state && item->itemID < state->gameReadiness.size()
            ? state->gameReadiness[item->itemID]
            : kiki::native::game_readiness::State{};
    const bool mixed = libraryHasVpxTables(state);
    const auto integration = state && item->itemID < state->tables.size()
        ? state->tables[item->itemID].integration : TableIntegration::Unknown;
    const auto requirement = state && item->itemID < state->tables.size()
        ? state->tables[item->itemID].pinMameRom.requirement : kiki::native::table_script::RomRequirement::Unknown;
    const bool standalone = state && item->itemID < state->tables.size() &&
        state->tables[item->itemID].standaloneExtractedRoot;
    const auto *presentation = dashboardPresentation(state, item->itemID);
    const bool favorite = presentation && presentation->favorite;
    RECT card = item->rcItem;
    const int availableCardSize = std::max(
        1L, std::min(card.right - card.left, card.bottom - card.top));
    const int cardInset = std::clamp(
        availableCardSize / 32, 2, dpiPixels(dpi, 7));
    InflateRect(&card, -cardInset, -cardInset);
    const int cardRadius = std::clamp(
        availableCardSize / 10, dpiPixels(dpi, 8), dpiPixels(dpi, 22));
    HBRUSH background = CreateSolidBrush(colors.well);
    FillRect(item->hDC, &item->rcItem, background);
    DeleteObject(background);
    const int border = selected ? dpiPixels(dpi, 2) : 1;
    ui_style::drawPanel(item->hDC, card, dpi, colors.well, selected ? colors.group : colors.selected,
                        selected ? colors.accent : colors.line, cardRadius, border);
    // Keep the image inside the antialiased border, including partially visible rows.
    const int saved = SaveDC(item->hDC);
    const int inner = std::max(1, cardRadius - 2*border);
    HRGN clip = CreateRoundRectRgn(card.left + border, card.top + border, card.right - border + 1,
                                   card.bottom - border + 1, inner, inner);
    ExtSelectClipRgn(item->hDC, clip, RGN_AND);
    bool artwork = false;
    if (presentation && !presentation->artworkPath.empty()) {
        artwork = state->dashboardArtwork.drawCoverImage(
            item->hDC, card, presentation->artworkPath);
        if (!artwork && state->dashboardArtwork.loading(presentation->artworkPath)) {
            RECT hint = card;
            hint.bottom = hint.top + (hint.bottom - hint.top) / 2;
            const auto font = SelectObject(item->hDC, state->smallFont);
            SetBkMode(item->hDC, TRANSPARENT);
            SetTextColor(item->hDC, ui_style::color::fieldText);
            DrawTextW(item->hDC, L"Loading artwork...", -1, &hint,
                DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            SelectObject(item->hDC, font);
        }
        if (state->dashboardArtwork.busy()) usePollTimerIntervalAppropriateForVisibleWork(state);
    }
    RestoreDC(item->hDC, saved);
    DeleteObject(clip);
    if (standalone) {
        const int cornerSize = std::clamp(
            availableCardSize / 5, dpiPixels(dpi, 24), dpiPixels(dpi, 52));
        const int warningSaved = SaveDC(item->hDC);
        HRGN warningClip = CreateRoundRectRgn(
            card.left, card.top, card.right + 1, card.bottom + 1,
            cardRadius, cardRadius);
        ExtSelectClipRgn(item->hDC, warningClip, RGN_AND);
        POINT corner[] = {
            {card.right - cornerSize, card.top - 1},
            {card.right + 1, card.top - 1},
            {card.right + 1, card.top + cornerSize}};
        HBRUSH warningBrush = CreateSolidBrush(ui_style::color::dangerStrong);
        HPEN warningPen = CreatePen(PS_SOLID, 1, ui_style::color::dangerEdge);
        HGDIOBJ previousBrush = SelectObject(item->hDC, warningBrush);
        HGDIOBJ previousPen = SelectObject(item->hDC, warningPen);
        Polygon(item->hDC, corner, static_cast<int>(std::size(corner)));
        SelectObject(item->hDC, previousPen);
        SelectObject(item->hDC, previousBrush);
        DeleteObject(warningPen);
        DeleteObject(warningBrush);
        const int markInset = std::max(3, cornerSize / 11);
        const int markSize = std::max(dpiPixels(dpi, 15), cornerSize * 2 / 5);
        RECT mark{card.right - markInset - markSize,
                  card.top + markInset,
                  card.right - markInset,
                  card.top + markInset + markSize};
        SelectObject(item->hDC, state && state->font
                                      ? state->font
                                      : GetStockObject(DEFAULT_GUI_FONT));
        SetBkMode(item->hDC, TRANSPARENT);
        SetTextColor(item->hDC, ui_style::color::dangerText);
        DrawTextW(item->hDC, L"!", -1, &mark,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        RestoreDC(item->hDC, warningSaved);
        DeleteObject(warningClip);
    }
    SetBkMode(item->hDC, TRANSPARENT);
    const int cardHeight = std::max(
        1, static_cast<int>(card.bottom - card.top));
    if (cardHeight < dpiPixels(dpi, 110)) {
        RECT compactTitle = card;
        const int compactPadding = std::max(3, cardHeight / 12);
        InflateRect(&compactTitle, -compactPadding, -compactPadding);
        const int iconSize = std::max(14, cardHeight / 5);
        compactTitle.bottom -= iconSize + compactPadding;
        if (artwork) drawTableTitleBackground(item->hDC, compactTitle,
                                 std::max(6, cardHeight / 12));
        InflateRect(&compactTitle, -compactPadding, -compactPadding / 2);
        SelectObject(item->hDC, state && state->font ? state->font :
                                                       GetStockObject(DEFAULT_GUI_FONT));
        SetTextColor(item->hDC, colors.text);
        kiki::native::drawFittedText(item->hDC,
            reinterpret_cast<HFONT>(GetCurrentObject(item->hDC, OBJ_FONT)),
            label, compactTitle, true);
        const int gap = std::max(4, iconSize / 3);
        const int iconsTop = card.bottom - compactPadding - iconSize;
        drawStatusRow(item->hwndItem, item->itemID, item->hDC, state, card, dpi, iconsTop, iconSize, gap,
            mixed, integration, requirement, readiness);
        return;
    }

    const int horizontalPad = std::max(12, cardHeight / 8);
    if (favorite) {
        RECT star{card.right - horizontalPad - dpiPixels(dpi, 24),
                  card.top + dpiPixels(dpi, 8),
                  card.right - horizontalPad,
                  card.top + dpiPixels(dpi, 32)};
        SelectObject(item->hDC, state && state->font ? state->font :
                                                       GetStockObject(DEFAULT_GUI_FONT));
        SetTextColor(item->hDC, colors.accent);
        DrawTextW(item->hDC, L"\u2605", -1, &star,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    RECT title = card;
    title.left += horizontalPad;
    title.right -= horizontalPad;
    const int detailHeight = std::max(18, cardHeight / 6);
    title.bottom = card.bottom - detailHeight - std::max(7, cardHeight / 16);
    title.top = std::max(card.top + std::max(12, cardHeight / 7),
                         title.bottom - std::max(24, cardHeight / 4));
    RECT titleBackground = title;
    InflateRect(&titleBackground, dpiPixels(dpi, 8), dpiPixels(dpi, 4));
    if (artwork) drawTableTitleBackground(item->hDC, titleBackground,
                             std::max(8, cardHeight / 14));
    const bool roomyTitle = cardHeight >= dpiPixels(dpi, 140);
    SelectObject(item->hDC,
                 state ? (roomyTitle && state->titleFont
                              ? state->titleFont : state->font)
                       : GetStockObject(DEFAULT_GUI_FONT));
    SetTextColor(item->hDC, colors.text);
    kiki::native::drawFittedText(item->hDC,
        reinterpret_cast<HFONT>(GetCurrentObject(item->hDC, OBJ_FONT)),
        label, title, true);
    const int iconSize = std::clamp(detailHeight - 2,
                                    dpiPixels(dpi, 22), dpiPixels(dpi, 34));
    const int iconTop = title.bottom + 2;
    const int iconGap = std::max(8, iconSize / 3);
    drawStatusRow(item->hwndItem, item->itemID, item->hDC, state, card, dpi, iconTop, iconSize, iconGap,
        mixed, integration, requirement, readiness);
}
}  // namespace kiki::gadget_app
