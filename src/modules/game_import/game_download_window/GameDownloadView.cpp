#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "modules/workspace/shell/PickerCard.h"
#include "modules/workspace/shell/DownloadBrowser.h"
#include "GameDownloadWindowDetail.h"
#include "platform/windows/style/SpecialtyColors.h"
#include "platform/windows/style/Style.h"
#include "platform/windows/style/SemanticColors.h"

#include "modules/game_library/stern/SternGameCode.h"
#include "modules/workspace/shell/ThemedListBox.h"
#include "platform/windows/dialogs/TextInputStyle.h"

#include <algorithm>
#include <filesystem>
#include <map>

namespace ui_style = kiki::native::ui_style;

namespace kiki::native::game_download_window {
namespace {

using tool_chrome::scaled;

HWND add(const State &state, const wchar_t *className, const wchar_t *text, DWORD style, int id) {
    return tool_chrome::addChild(state.window, state.instance, className, text, style, id);
}

HFONT derivedFont(HWND control, int weight, int heightDelta) {
    HFONT base = reinterpret_cast<HFONT>(SendMessageW(control, WM_GETFONT, 0, 0));
    LOGFONTW description{};
    if (!base || !GetObjectW(base, sizeof(description), &description)) {
        return nullptr;
    }
    description.lfWeight = weight;
    if (heightDelta) {
        int sign;
        if (description.lfHeight < 0) {
            sign = -1;
        } else {
            sign = 1;
        }
        description.lfHeight += sign * heightDelta;
    }
    return CreateFontIndirectW(&description);
}

void drawClipped(HDC device, const std::wstring &text, RECT bounds, UINT format) {
    if (text.empty()) {
        return;
    }
    DrawTextW(device, text.c_str(), static_cast<int>(text.size()), &bounds,
              format | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
}

struct BadgeColors {
    COLORREF fill;
    COLORREF edge;
    COLORREF text;
};

BadgeColors badgeColors(game_download::BadgeTone tone, const tool_theme::Theme &theme) {
    switch (tone) {
        case game_download::BadgeTone::Accent:
            return {ui_style::badge::supportedFill, ui_style::badge::supportedEdge,
                    ui_style::badge::supportedText};
        case game_download::BadgeTone::Warning:
            return {ui_style::badge::unsupportedFill, ui_style::badge::unsupportedEdge,
                    ui_style::badge::unsupportedText};
        case game_download::BadgeTone::Neutral:
            break;
    }
    return {theme.well, theme.edge, theme.text};
}

constexpr int filterTop = dialog_chrome::headerHeight + ui_style::space::medium;

download_browser::Layout bandsFor(HWND window) {
    return {window, scaled(window, filterTop + 116), kProgressBarHeight, true};
}

// Presence only. Recheck the file on a worker when the user asks to install it.
LocalCopy measureLocalCopy(const std::wstring &destination) {
    LocalCopy copy;
    copy.downloaded = regularFile(destination);
    if (copy.downloaded) {
        return copy;
    }
    std::error_code ignored;
    const auto partial = std::filesystem::file_size(std::filesystem::path(destination + L".part"), ignored);
    if (!ignored) {
        copy.partialBytes = partial;
    }
    return copy;
}

} // namespace

void State::createControls() {
    add(*this, L"BUTTON", L"Pin window", BS_PUSHBUTTON, IdPin);
    add(*this, L"BUTTON", L"Close window", BS_PUSHBUTTON, IdClose);
    HWND search = add(*this, L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, IdSearch);
    SendMessageW(search, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Search games and ROMs"));
    add(*this, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, IdPlatformFilter);
    rebuildPlatforms();
    HWND edition = add(*this, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, IdEditionFilter);
    for (const wchar_t *label : {L"All editions", L"Pro only", L"Premium/LE only"}) {
        SendMessageW(edition, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
    }
    add(*this, L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, IdCatalogNote);
    HWND source = add(*this, L"BUTTON", kUseKikiDrive, BS_AUTOCHECKBOX | WS_TABSTOP, IdUseKikiDrive);
    tool_chrome::applyCheckBoxTheme(source, brushes.theme());
    add(*this, L"BUTTON", L"Check Stern for releases", BS_PUSHBUTTON | WS_TABSTOP, IdRefreshCatalog);
    HWND list =
        add(*this, L"LISTBOX", L"",
            LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT | WS_TABSTOP, IdList);
    SendMessageW(list, LB_SETITEMHEIGHT, 0, scaled(window, kRowHeight));
    themed_list_box::apply(list, brushes.theme());
    add(*this, L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, IdStatus);
    add(*this, L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, IdDestination);
    add(*this, L"STATIC", L"", SS_LEFT | SS_NOPREFIX, IdNotice);
    add(*this, L"BUTTON", L"Download", BS_DEFPUSHBUTTON | WS_TABSTOP, IdPrimary);
    add(*this, L"BUTTON", L"Open downloads folder", BS_PUSHBUTTON | WS_TABSTOP, IdOpenFolder);
    add(*this, L"BUTTON", L"Close", BS_PUSHBUTTON | WS_TABSTOP, IdCloseButton);
    dialog_chrome::watchButtons(window);
}

void State::createFonts() {
    HFONT previousTitle = titleFont;
    HFONT previousSmall = smallFont;
    HWND list = GetDlgItem(window, IdList);
    titleFont = derivedFont(list, FW_SEMIBOLD, 2);
    smallFont = derivedFont(list, FW_NORMAL, -1);
    if (previousTitle) {
        DeleteObject(previousTitle);
    }
    if (previousSmall) {
        DeleteObject(previousSmall);
    }
}

void State::layout() const {
    if (!window) {
        return;
    }
    const auto b = bandsFor(window);
    const auto px = [this](int n) { return scaled(window, n); };
    const int margin = b.margin, gap = b.gap, contentWidth = b.width;
    const int right = margin + contentWidth, lineHeight = b.lineHeight;
    const int top = px(filterTop);
    dialog_chrome::layoutCaption(window, {IdPin, IdClose});
    const int platform = px(140), edition = px(156);
    MoveWindow(GetDlgItem(window, IdPlatformFilter), margin, top, platform, px(300), TRUE);
    text_input_style::place(GetDlgItem(window, IdSearch), margin + platform + gap, top,
                            contentWidth - platform - edition - 2 * gap, px(38));
    MoveWindow(GetDlgItem(window, IdEditionFilter), right - edition, top, edition, px(260), TRUE);
    // Source and refresh stay on their own line even at minimum width.
    const int checkWidth = px(202);
    MoveWindow(GetDlgItem(window, IdUseKikiDrive), margin, top + px(48),
               std::max(1, contentWidth - checkWidth - gap), px(36), TRUE);
    MoveWindow(GetDlgItem(window, IdRefreshCatalog), right - checkWidth, top + px(48), checkWidth, px(36), TRUE);
    MoveWindow(GetDlgItem(window, IdCatalogNote), margin, top + px(90), contentWidth, lineHeight, TRUE);
    b.placeList(window, IdList);
    MoveWindow(GetDlgItem(window, IdStatus), margin, b.statusTop, contentWidth, lineHeight, TRUE);
    MoveWindow(GetDlgItem(window, IdDestination), margin, b.destinationTop, contentWidth, lineHeight, TRUE);
    MoveWindow(GetDlgItem(window, IdNotice), margin, b.noticeTop, contentWidth, lineHeight * 2, TRUE);

    MoveWindow(GetDlgItem(window, IdOpenFolder), margin, b.actionsTop, px(200),
               px(dialog_chrome::actionHeight), TRUE);
    dialog_chrome::layoutActions(window, {{IdCloseButton, 90}, {IdPrimary, 220}});
}

RECT State::progressBarRect() const {
    return bandsFor(window).track;
}

void State::applyTheme() {
    if (!window || !brushes.updateDialog(context.launchpadPalette)) {
        return;
    }
    tool_chrome::applyFrame(window, brushes.theme());
    themed_list_box::apply(GetDlgItem(window, IdList), brushes.theme());
    tool_chrome::applyCheckBoxTheme(GetDlgItem(window, IdUseKikiDrive), brushes.theme());
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW | RDW_NOERASE);
}

void State::togglePinned() {
    if (!window) {
        return;
    }
    pinPreferenceExplicit = true;
    tool_chrome::setPinned(window, !tool_chrome::pinned(window));
    InvalidateRect(GetDlgItem(window, IdPin), nullptr, FALSE);
    savePlacement();
}

void State::savePlacement() const {
    if (window && context.paths) {
        tool_placement::save(window, *context.paths, kPlacementScope, kPlacementKey, pinPreferenceExplicit);
    }
}

void State::setNotice(const game_download::RowNotice &notice) {
    if (!window) {
        return;
    }
    HWND control = GetDlgItem(window, IdNotice);
    const bool colorChanged = noticeWarning != notice.warning;
    noticeWarning = notice.warning;
    if (tool_chrome::setTextIfChanged(control, notice.text.c_str()) || colorChanged) {
        InvalidateRect(control, nullptr, TRUE);
    }
}

void State::setStatus(const std::wstring &text) const {
    if (window) {
        tool_chrome::setTextIfChanged(GetDlgItem(window, IdStatus), text.c_str());
    }
}

void State::planChoices() {
    // Rows borrow pointers from the session catalog. Preserve the selection
    // by value while publisher releases or account grants are replaced.
    if (const auto *selection = selectedChoice()) {
        previousImage = *selection->image;
    }
    rows.clear();
    rowCopies.clear();
    choices.clear();
    sessionCatalog = stern_manifest::publisherImages(releases);
    for (auto &image : sessionCatalog) {
        if (!game_download::usesRomSet(image)) {
            continue;
        }
        // Old private catalogs can still carry static package metadata. Only
        // the current account's explicitly granted versions are selectable.
        image.packageDriveFileId.clear();
        image.packageFileName.clear();
        image.packageBytes = 0;
        image.packageSha256.clear();
        if (const auto *offer = allowedFiles.romSet(image.gameId, image.version)) {
            image.packageDriveFileId = offer->id;
            image.packageFileName = game_download::downloadFileName(image);
            image.packageBytes = offer->bytes;
            image.packageSha256 = offer->checksum;
        }
    }
    // A missing mirror grant must never hide a public Stern URL.
    for (auto &image : sessionCatalog) {
        if (image.platform == L"spike2" && !image.driveFileId.empty() &&
            !allowedFiles.allowsFile(image.driveFileId, image.bytes, image.sha1Hex)) {
            image.driveFileId.clear();
        }
    }
    choices = game_download::planDownloadChoices(sessionCatalog, profiles);
    // Conversion asks for a specific version. Browsing lists only the newest
    // publisher image per game directory (Pro and Premium/LE are distinct).
    if (!context.matchingGameDirectory.empty()) {
        return;
    }
    std::map<std::pair<std::wstring, std::wstring>, std::wstring_view> newest;
    const auto key = [](const GameDownloadOffer &image) {
        return std::make_pair(image.platform, stern::imageGameDirectory(image));
    };
    for (const auto &choice : choices) {
        const auto &image = *choice.image;
        if (image.url.empty()) {
            continue;
        }
        auto &version = newest[key(image)];
        if (game_download::compareVersions(image.version, version) > 0) {
            version = image.version;
        }
    }
    choices.erase(std::remove_if(choices.begin(), choices.end(),
                                 [&](const auto &choice) {
                                     const auto &image = *choice.image;
                                     return !image.url.empty() &&
                                            game_download::compareVersions(image.version,
                                                                           newest.at(key(image))) < 0;
                                 }),
                  choices.end());
}

bool State::allowsDownload(const GameDownloadOffer &image) const {
    if (image.platform == L"spike2") {
        return !image.secure && (!preferKikiDrive || image.driveFileId.empty() ||
                                 allowedFiles.allowsFile(image.driveFileId, image.bytes, image.sha1Hex));
    }
    if (game_download::usesRomSet(image)) {
        if (!preferKikiDrive) {
            return image.url.rfind(L"https://", 0) == 0;
        }
        return game_download::romSetAvailable(image) &&
               allowedFiles.allowsRomSet(image.gameId, image.version, image.packageDriveFileId,
                                         image.packageBytes, image.packageSha256);
    }
    if (!game_download::usesIndependentPackage(image)) {
        return false;
    }
    if (!allowedFiles.allowsFile(image.packageDriveFileId, image.packageBytes, image.packageSha256)) {
        return false;
    }
    return allowedSystems.allows(downloadSystem(image));
}

void State::rebuildPlatforms() {
    using Filter = game_download::PlatformFilter;
    HWND combo = GetDlgItem(window, IdPlatformFilter);
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    if (!context.updateGameId.empty()) {
        platformFilter = updatePlatform(context.updateGameId);
    }
    bool found = false;
    auto append = [&](Filter filter, const wchar_t *label) {
        auto index = SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
        SendMessageW(combo, CB_SETITEMDATA, index, static_cast<LPARAM>(filter));
        if (platformFilter == filter) {
            found = true;
        }
    };
    append(Filter::All, L"All");
    append(Filter::Spike2, L"Spike 2");
    std::vector<Filter> added;
    for (const auto &offer : game_download::systemOffers()) {
        if (offer.image.url.empty() && !allowsDownload(offer.image)) {
            continue;
        }
        const auto filter = game_download::platformFor(offer.image.platform);
        if (std::find(added.begin(), added.end(), filter) != added.end()) {
            continue;
        }
        append(filter, offer.label.c_str());
        added.push_back(filter);
    }
    if (!found) {
        platformFilter = Filter::All;
    }
}

void State::refreshCatalogNote() const {
    if (game_download::systemFilter(platformFilter)) {
        tool_chrome::setTextIfChanged(GetDlgItem(window, IdCatalogNote), L"Game downloads");
        return;
    }
    const wchar_t *source;
    if (sternManifestLoaded) {
        source = L"Stern checked this session";
    } else {
        if (!releases.empty()) {
            source = L"Saved Stern releases";
        } else {
            source = L"Bundled Stern releases";
        }
    }
    tool_chrome::setTextIfChanged(GetDlgItem(window, IdCatalogNote), source);
}

void State::refreshDestination() {
    /* The downloads folder may not exist yet; its parent sits on the same
     * volume and answers the same question. */
    const std::wstring folder = game_download::downloadsFolder(context.libraryRoot);
    ULARGE_INTEGER available{};
    freeSpace = {};
    if (GetDiskFreeSpaceExW(folder.c_str(), &available, nullptr, nullptr) ||
        GetDiskFreeSpaceExW(context.libraryRoot.c_str(), &available, nullptr, nullptr)) {
        freeSpace = {true, available.QuadPart};
    }
    tool_chrome::setTextIfChanged(GetDlgItem(window, IdDestination),
                                  game_download::destinationLine(context.libraryRoot, freeSpace).c_str());
}

void State::refreshFilters() const {
    const bool independent = game_download::systemFilter(platformFilter);
    HWND combo = GetDlgItem(window, IdPlatformFilter);
    for (int i = 0; i < SendMessageW(combo, CB_GETCOUNT, 0, 0); ++i) {
        if (SendMessageW(combo, CB_GETITEMDATA, i, 0) == static_cast<LRESULT>(platformFilter)) {
            SendMessageW(combo, CB_SETCURSEL, i, 0);
        }
    }
    EnableWindow(GetDlgItem(window, IdEditionFilter), !independent);
    int visibility;
    if (allowedFiles.hasDownloads()) {
        visibility = SW_SHOW;
    } else {
        visibility = SW_HIDE;
    }
    ShowWindow(GetDlgItem(window, IdUseKikiDrive), visibility);
    const wchar_t *refreshLabel;
    if (independent) {
        refreshLabel = L"Manufacturer website";
    } else {
        refreshLabel = L"Check Stern for releases";
    }
    tool_chrome::setTextIfChanged(GetDlgItem(window, IdRefreshCatalog), refreshLabel);
    SendMessageW(GetDlgItem(window, IdEditionFilter), CB_SETCURSEL, static_cast<WPARAM>(editionFilter), 0);
    WPARAM checkState;
    if ((preferKikiDrive || game_download::driveOnlyFilter(platformFilter))) {
        checkState = BST_CHECKED;
    } else {
        checkState = BST_UNCHECKED;
    }
    SendMessageW(GetDlgItem(window, IdUseKikiDrive), BM_SETCHECK, checkState, 0);
    InvalidateRect(GetDlgItem(window, IdEditionFilter), nullptr, FALSE);
    InvalidateRect(GetDlgItem(window, IdUseKikiDrive), nullptr, FALSE);
}

void State::refreshRows() {
    const GameDownloadChoice *previous = selectedChoice();
    const GameDownloadOffer *keep;
    if (previous) {
        keep = previous->image;
    } else {
        keep = nullptr;
    }
    const std::wstring query = searchText();
    rows.clear();
    rowCopies.clear();
    placeholder.clear();
    const bool independent = game_download::systemFilter(platformFilter);
    {
        decltype(choices) available;
        if (independent) {
            available = game_download::independentChoices();
        } else {
            available = choices;
        }
        if (platformFilter == game_download::PlatformFilter::All) {
            const auto native = game_download::independentChoices();
            available.insert(available.end(), native.begin(), native.end());
            std::stable_sort(available.begin(), available.end(),
                             [](const auto &a, const auto &b) { return a.displayName < b.displayName; });
        }
        game_download::EditionFilter filter;
        if (independent) {
            filter = game_download::EditionFilter::All;
        } else {
            filter = editionFilter;
        }
        rows = game_download::filterChoices(available, {query, filter, platformFilter});
        rows.erase(
            std::remove_if(rows.begin(), rows.end(),
                           [&](const GameDownloadChoice &choice) {
                               if (choice.image->url.empty() && !allowsDownload(*choice.image)) {
                                   return true;
                               }
                               if (!context.updateGameId.empty()) {
                                   const auto &image = *choice.image;
                                   const auto matches = [&](const std::wstring &id) {
                                       return _wcsicmp(context.updateGameId.c_str(), id.c_str()) == 0;
                                   };
                                   // Some Stern files serve multiple editions or a renamed profile.
                                   const bool spike = stern::supportsSdImage(image.platform, image.secure);
                                   if (!matches(image.gameId) &&
                                       !(spike && (matches(stern::imageGameDirectory(image)) ||
                                                   matches(choice.runtimeProfileId.substr(
                                                       0, choice.runtimeProfileId.find(L'/')))))) {
                                       return true;
                                   }
                               }
                               return !game_download::matchesRequestedRelease(
                                   *choice.image, context.matchingGameDirectory, context.matchingVersion);
                           }),
            rows.end());
        for (const GameDownloadChoice &choice : rows) {
            // A personalized transfer always starts afresh, even if a
            // previous member left a ZIP of this version in Downloads.
            if (preferKikiDrive && game_download::usesRomSet(*choice.image)) {
                rowCopies.emplace_back();
            } else {
                rowCopies.push_back(measureLocalCopy(game_download::downloadDestinationForTransfer(
                    context.libraryRoot, *choice.image, preferKikiDrive)));
            }
            rowCopies.back().installed =
                !choice.runtimeProfileId.empty() &&
                std::any_of(context.installedProfiles.begin(), context.installedProfiles.end(),
                            [&](const auto &profile) {
                                return _wcsicmp(profile.c_str(), choice.runtimeProfileId.c_str()) == 0;
                            });
        }
        if (rows.empty() && !context.updateGameId.empty()) {
            placeholder = L"No releases match this game and the current filters.";
        } else if (rows.empty() && !context.matchingGameDirectory.empty()) {
            placeholder = L"No matching image is listed. Check Stern releases, or use a local image. Your "
                          L"extracted game remains playable.";
        } else if (rows.empty()) {
            if (query.empty()) {
                placeholder = std::wstring(L"No downloads match the current filters.");
            } else {
                placeholder = L"No download matches \"" + query + L"\".";
            }
        }
    }

    HWND list = GetDlgItem(window, IdList);
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    if (rows.empty()) {
        SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(placeholder.c_str()));
    } else {
        for (const GameDownloadChoice &choice : rows) {
            SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(choice.displayName.c_str()));
        }
    }
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list, nullptr, TRUE);
    if (keep) {
        selectImage(keep);
    }
    if (previousImage) {
        for (const auto &row : rows) {
            const auto &image = *row.image;
            if (image.platform == previousImage->platform && image.gameId == previousImage->gameId &&
                image.version == previousImage->version && image.url == previousImage->url) {
                selectImage(row.image);
                break;
            }
        }
        previousImage.reset();
    }
    if ((!context.matchingGameDirectory.empty() || !context.updateGameId.empty()) && !rows.empty() &&
        selectedRow() < 0) {
        SendMessageW(list, LB_SETCURSEL, 0, 0);
    }
    refreshSelection();
}

void State::refreshSelection() {
    bandsFor(window).invalidateSelection(window);
    const int row = selectedRow();
    if (row >= 0) {
        const GameDownloadChoice &choice = rows[static_cast<std::size_t>(row)];
        const auto transfer = game_download::planTransfer(*choice.image, preferKikiDrive);
        setNotice(
            game_download::rowNotice(choice, transfer, rowCopies[static_cast<std::size_t>(row)], freeSpace));
    } else if (!downloading && game_download::systemFilter(platformFilter)) {
        setNotice({L"Select a game to download and begin setup.", false});
    } else if (!downloading) {
        setNotice({});
    }
    refreshActions();
}

void State::refreshActions() const {
    const game_download::PrimaryButton primary = game_download::primaryButtonFor(primaryInputs());
    HWND primaryButton = GetDlgItem(window, IdPrimary);
    std::wstring label;
    if (!context.matchingGameDirectory.empty() &&
        primary.action == game_download::PrimaryAction::InstallDownloadedCopy) {
        label = std::wstring(L"Convert with this image");
    } else {
        label = primary.label;
    }
    if (downloading && verifyingLocalCopy) {
        label = L"Cancel verification";
    }
    if (tool_chrome::setTextIfChanged(primaryButton, label.c_str())) {
        InvalidateRect(primaryButton, nullptr, FALSE);
    }
    EnableWindow(primaryButton,
                 primary.enabled && !checkingStern && !(downloadCancel && downloadCancel->load()));
    /* The list stays visible during a transfer so the row and its badges
     * remain in view, but nothing else can be picked until it ends. */
    EnableWindow(GetDlgItem(window, IdList), !downloading);
    EnableWindow(GetDlgItem(window, IdPlatformFilter),
                 !downloading && context.matchingGameDirectory.empty() && context.updateGameId.empty());
    const auto *choice = selectedChoice();
    const bool driveOnly = game_download::driveOnlyFilter(platformFilter) ||
                           (choice && game_download::usesDriveOnlyPackage(*choice->image));
    WPARAM checkState;
    if ((driveOnly || preferKikiDrive)) {
        checkState = BST_CHECKED;
    } else {
        checkState = BST_UNCHECKED;
    }
    SendMessageW(GetDlgItem(window, IdUseKikiDrive), BM_SETCHECK, checkState, 0);
    EnableWindow(GetDlgItem(window, IdUseKikiDrive), !downloading && !driveOnly);
    EnableWindow(GetDlgItem(window, IdRefreshCatalog), !downloading && !checkingStern);
}

int State::selectedRow() const {
    if (rows.empty()) {
        return -1;
    }
    const LRESULT index = SendMessageW(GetDlgItem(window, IdList), LB_GETCURSEL, 0, 0);
    if (index == LB_ERR || index < 0 || static_cast<std::size_t>(index) >= rows.size()) {
        return -1;
    }
    return static_cast<int>(index);
}

const GameDownloadChoice *State::selectedChoice() const {
    const int row = selectedRow();
    if (row < 0) {
        return nullptr;
    }
    return &rows[static_cast<std::size_t>(row)];
}

std::wstring State::searchText() const {
    HWND control = GetDlgItem(window, IdSearch);
    const int length = GetWindowTextLengthW(control);
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(control, text.data(), length + 1);
    text.resize(static_cast<std::size_t>(length));
    return text;
}

void State::selectImage(const GameDownloadOffer *image) {
    for (std::size_t index = 0; index < rows.size(); ++index) {
        if (rows[index].image != image) {
            continue;
        }
        SendMessageW(GetDlgItem(window, IdList), LB_SETCURSEL, static_cast<WPARAM>(index), 0);
        return;
    }
}

void State::drawRow(const DRAWITEMSTRUCT *item) const {
    if (!item) {
        return;
    }
    const tool_theme::Theme &theme = brushes.theme();
    HWND list = item->hwndItem;
    picker_card::background(*item, theme);
    if (item->itemID == static_cast<UINT>(-1)) {
        return;
    }
    SetBkMode(item->hDC, TRANSPARENT);

    if (rows.empty()) {
        /* The single placeholder row: a centered message, never selected. */
        SetTextColor(item->hDC, theme.muted);
        drawClipped(item->hDC, placeholder, item->rcItem, DT_CENTER | DT_VCENTER);
        return;
    }
    if (item->itemID >= rows.size()) {
        return;
    }
    const GameDownloadChoice &choice = rows[item->itemID];
    const LocalCopy &copy = rowCopies[item->itemID];

    const RECT card = picker_card::draw(*item, theme);

    // Reserve the platform tag on the title line, leaving the transfer facts full width.
    const int textLeft = card.left + scaled(list, ui_style::form::rowPadding);
    const int textRight = card.right - scaled(list, ui_style::form::rowPadding);
    const bool spike = stern::supportsSdImage(choice.image->platform, choice.image->secure);
    int titleRight;
    if (spike) {
        titleRight = textRight - scaled(list, 84);
    } else {
        titleRight = textRight;
    }
    if (spike) {
        const int top = card.top + scaled(list, 6);
        const RECT tag{titleRight + scaled(list, 8), top, textRight, top + scaled(list, 22)};
        ui_style::fillSurface(item->hDC, tag, theme.well, theme.edge, scaled(list, 22));
        HGDIOBJ previous;
        if (smallFont) {
            previous = SelectObject(item->hDC, smallFont);
        } else {
            previous = nullptr;
        }
        SetTextColor(item->hDC, theme.text);
        const wchar_t *name = L"SPIKE 2";
        drawClipped(item->hDC, name, tag, DT_CENTER | DT_VCENTER);
        if (previous) {
            SelectObject(item->hDC, previous);
        }
    }
    {
        HGDIOBJ previous;
        if (smallFont) {
            previous = SelectObject(item->hDC, smallFont);
        } else {
            previous = nullptr;
        }
        const int badgeHeight = scaled(list, 19);
        const int badgeTop = card.bottom - badgeHeight - scaled(list, 7);
        int badgeLeft = textLeft;
        for (const game_download::RowBadge &badge : game_download::rowBadges(choice, copy, preferKikiDrive)) {
            SIZE size{};
            GetTextExtentPoint32W(item->hDC, badge.label.c_str(), static_cast<int>(badge.label.size()),
                                  &size);
            const int badgeWidth = size.cx + scaled(list, 18);
            if (badgeLeft + badgeWidth > textRight) {
                break;
            }
            const RECT pill{badgeLeft, badgeTop, badgeLeft + badgeWidth, badgeTop + badgeHeight};
            const BadgeColors colors = badgeColors(badge.tone, theme);
            ui_style::fillSurface(item->hDC, pill, colors.fill, colors.edge, badgeHeight);
            SetTextColor(item->hDC, colors.text);
            drawClipped(item->hDC, badge.label, pill, DT_CENTER | DT_VCENTER);
            badgeLeft += badgeWidth + scaled(list, 6);
        }
        if (previous) {
            SelectObject(item->hDC, previous);
        }
    }

    const game_download::RowText text = game_download::rowText(choice, preferKikiDrive);
    const int lineHeight = scaled(list, 23);
    const int lineTop = card.top + scaled(list, 8);
    {
        HGDIOBJ previous;
        if (titleFont) {
            previous = SelectObject(item->hDC, titleFont);
        } else {
            previous = nullptr;
        }
        SetTextColor(item->hDC, theme.text);
        drawClipped(item->hDC, text.title, RECT{textLeft, lineTop, titleRight, lineTop + lineHeight},
                    DT_LEFT | DT_VCENTER);
        if (previous) {
            SelectObject(item->hDC, previous);
        }
    }
    {
        HGDIOBJ previous;
        if (smallFont) {
            previous = SelectObject(item->hDC, smallFont);
        } else {
            previous = nullptr;
        }
        SetTextColor(item->hDC, theme.muted);
        drawClipped(item->hDC, text.detail,
                    RECT{textLeft, lineTop + lineHeight, textRight, lineTop + 2 * lineHeight},
                    DT_LEFT | DT_VCENTER);
        if (previous) {
            SelectObject(item->hDC, previous);
        }
    }
}

void State::paintBrowser(HDC device, const RECT &client) const {
    const auto &theme = brushes.theme();
    const auto b = bandsFor(window);
    b.frame(window, device, client, theme, IdList, kWindowTitle, L"Choose a game and edition to download.");
    if (!IsRectEmpty(&b.selection)) {
        const auto *choice = selectedChoice();
        const GameDownloadOffer *image;
        if (choice) {
            image = choice->image;
        } else {
            image = nullptr;
        }
        std::uint64_t bytes;
        if (image) {
            bytes = game_download::downloadBytesForTransfer(*image, preferKikiDrive);
        } else {
            bytes = 0;
        }
        std::wstring source;
        if (image) {
            source = game_download::planTransfer(*image, preferKikiDrive).sourceName;
        } else {
            source = L"";
        }
        std::wstring size;
        if (bytes) {
            size = game_download::gigabytesText(bytes) + L" GB";
        } else {
            size = L"Unknown";
        }
        std::wstring selectionTitle;
        if (choice) {
            selectionTitle = choice->displayName;
        } else {
            selectionTitle = L"Select a release to see its details.";
        }
        std::wstring versionLabel;
        if (image) {
            versionLabel = image->version;
        } else {
            versionLabel = L"\u2014";
        }
        std::wstring sizeLabel;
        if (image) {
            sizeLabel = size;
        } else {
            sizeLabel = L"\u2014";
        }
        std::wstring sourceLabel;
        if (source.empty()) {
            sourceLabel = L"\u2014";
        } else {
            sourceLabel = source;
        }
        download_browser::paintSelection(
            window, device, b.selection, theme, titleFont, L"Selected ROM", selectionTitle,
            {{{L"Version", versionLabel}, {L"Download", sizeLabel}, {L"Source", sourceLabel}}},
            ui_style::setup::Mark::Archive);
    }
    if (downloading) {
        ui_style::form::downloadProgress(device, window, b.track, theme, downloadedBytes,
                                         downloadingTotalBytes);
    }
}

} // namespace kiki::native::game_download_window
