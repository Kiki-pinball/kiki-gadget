#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "modules/workspace/shell/PickerCard.h"
#include "modules/workspace/shell/DialogChrome.h"
#include "BackglassWindowDetail.h"
#include "platform/windows/style/Style.h"
#include "TopperLibrary.h"
#include "TopperMedia.h"
#include "BackglassInstall.h"
#include "RomSource.h"
#include "BackglassLayout.h"
#include "TopperSource.h"
#include "platform/windows/CentralDataRoot.h"

#include "modules/workspace/shell/ThemedListBox.h"
#include "platform/windows/dialogs/TextInputStyle.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <iterator>

namespace kiki::native::backglass {
namespace {

using tool_chrome::scaled;

HWND add(const State &state, const wchar_t *className, const wchar_t *text,
         DWORD style, int id) {
    if (_wcsicmp(className, L"BUTTON") == 0) style |= WS_TABSTOP;
    return tool_chrome::addChild(state.window, state.instance, className,
                                 text, style, id);
}

/* "mp4" from "family__variant.MP4". Neither Drive fetch path reports a
 * file size (the gateway's folder listing and the public folder page both
 * carry names only), so the extension is everything a library row can add
 * beyond its name. */
std::wstring fileExtensionLabel(const std::wstring &fileName) {
    const std::size_t dot = fileName.rfind(L'.');
    if (dot == std::wstring::npos || dot + 1 >= fileName.size()) return {};
    std::wstring extension = fileName.substr(dot + 1);
    for (wchar_t &character : extension)
        character = static_cast<wchar_t>(std::towlower(character));
    return extension;
}

std::wstring joined(const std::vector<std::wstring> &items,
                    const wchar_t *separator) {
    std::wstring text;
    for (const std::wstring &item : items) {
        if (!text.empty()) text += separator;
        text += item;
    }
    return text;
}

HFONT derivedFont(HWND control, int weight, int heightDelta,
                  bool underlined = false) {
    HFONT base = reinterpret_cast<HFONT>(SendMessageW(control, WM_GETFONT, 0, 0));
    LOGFONTW description{};
    if (!base || !GetObjectW(base, sizeof(description), &description))
        return nullptr;
    description.lfWeight = weight;
    description.lfUnderline = underlined ? TRUE : FALSE;
    if (heightDelta) {
        const int sign = description.lfHeight < 0 ? -1 : 1;
        description.lfHeight += sign * heightDelta;
    }
    return CreateFontIndirectW(&description);
}

void drawClipped(HDC device, const std::wstring &text, RECT bounds,
                 UINT format) {
    if (text.empty()) return;
    DrawTextW(device, text.c_str(), static_cast<int>(text.size()), &bounds,
              format | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
}

struct ChipColors {
    COLORREF fill;
    COLORREF edge;
    COLORREF text;
};

/* Draws a pill with the current font and returns the x just past it, or
 * `left` unchanged when the label would not fit before `right`. */
int drawChip(HDC device, HWND list, const std::wstring &label, int left,
             int right, int lineTop, int lineHeight, const ChipColors &colors) {
    SIZE size{};
    GetTextExtentPoint32W(device, label.c_str(), static_cast<int>(label.size()), &size);
    const int chipWidth = size.cx + scaled(list, 14);
    if (left + chipWidth > right) return left;
    const RECT chip{left, lineTop + scaled(list, 2), left + chipWidth,
                    lineTop + lineHeight - scaled(list, 2)};
    HBRUSH chipBrush = CreateSolidBrush(colors.fill);
    HPEN chipPen = CreatePen(PS_SOLID, 1, colors.edge);
    HGDIOBJ oldBrush = SelectObject(device, chipBrush);
    HGDIOBJ oldPen = SelectObject(device, chipPen);
    const int radius = chip.bottom - chip.top;
    RoundRect(device, chip.left, chip.top, chip.right + 1, chip.bottom + 1,
              radius, radius);
    SelectObject(device, oldPen);
    SelectObject(device, oldBrush);
    DeleteObject(chipPen);
    DeleteObject(chipBrush);
    SetTextColor(device, colors.text);
    drawClipped(device, label, chip, DT_CENTER | DT_VCENTER);
    return left + chipWidth + scaled(list, 6);
}

int drawInstalledChip(HDC device, HWND list, int left, int right, int top, int height) {
    const auto colors = tool_theme::addButton(false);
    return drawChip(device, list, topper_media::kInstalledLabel, left, right, top, height,
                    ChipColors{colors.fill, colors.edge, colors.text});
}

}  // namespace

std::wstring featureLabel(const std::wstring &feature) {
    if (feature == L"FullDMD") return L"Full DMD";
    if (feature == L"2Screens") return L"2 screens";
    if (feature == L"3Screens") return L"3 screens";
    return feature;
}

std::wstring State::headerTitle() const {
    return mediaHeaderTitle(context.kind,
                            context.gameDisplayName.empty()
                                ? L"Selected game" : context.gameDisplayName);
}

std::wstring State::gameLabel() const {
    return context.gameDisplayName.empty() ? L"this game"
                                           : context.gameDisplayName;
}

void State::createControls() {
    add(*this, L"BUTTON", L"Pin window", BS_PUSHBUTTON, IdPin);
    add(*this, L"BUTTON", L"Close window", BS_PUSHBUTTON, IdClose);
    add(*this, L"BUTTON", L"Close", BS_PUSHBUTTON, IdCloseButton);
    HWND search = add(*this, L"EDIT", L"",
                      ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, IdSearch);
    SendMessageW(search, EM_SETCUEBANNER, TRUE,
                 reinterpret_cast<LPARAM>(
                     L"Search the spreadsheet, e.g. King Kong"));
    add(*this, L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS,
        IdInstalledStatus);
    /* Shown by refreshInstalledStatus while a file is installed. */
    ShowWindow(add(*this, L"BUTTON", L"Show file", BS_PUSHBUTTON, IdShowFile),
               SW_HIDE);
    add(*this, L"STATIC", L"Looking up the Virtual Pinball Spreadsheet...",
        SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, IdCatalogNote);
    /* Shown by applyMediaKind in Topper mode only. */
    ShowWindow(add(*this, L"STATIC", L"", SS_LEFT | SS_NOPREFIX,
                   IdTopperGuide),
               SW_HIDE);
    add(*this, L"BUTTON", L"Open the spreadsheet", BS_PUSHBUTTON | WS_TABSTOP,
        IdOpenSpreadsheet);
    add(*this, L"BUTTON", L"Refresh spreadsheet", BS_PUSHBUTTON, IdRefreshSpreadsheet);
    HWND options = add(*this, L"LISTBOX", L"",
                       LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS |
                           LBS_NOINTEGRALHEIGHT | WS_TABSTOP,
                       IdOptions);
    SendMessageW(options, LB_SETITEMHEIGHT, 0, scaled(window, kRowHeight));
    themed_list_box::apply(options, brushes.theme());
    add(*this, L"BUTTON", L"Thank the creators", BS_PUSHBUTTON, IdFeedbackOpen);
    add(*this, L"BUTTON", L"Rate", BS_PUSHBUTTON, IdFeedbackRate);
    add(*this, L"BUTTON", L"Comment", BS_PUSHBUTTON, IdFeedbackComment);
    add(*this, L"BUTTON", L"Remind after 3 plays", BS_AUTOCHECKBOX, IdFeedbackChoice);
    add(*this, L"BUTTON", L"Reminders", BS_PUSHBUTTON, IdFeedbackAll);
    add(*this, L"BUTTON", L"Download and install", BS_DEFPUSHBUTTON, IdDownload);
    /* Renamed for the selected row's host by refreshActions. */
    add(*this, L"BUTTON", L"Open page", BS_PUSHBUTTON, IdOpenPage);
    add(*this, L"BUTTON", L"Install a downloaded file...", BS_PUSHBUTTON,
        IdInstallFile);
    add(*this, L"BUTTON", L"Remove backglass", BS_PUSHBUTTON, IdRemove);
    /* Topper mode only; applyMediaKind shows it when the app wired it. */
    ShowWindow(add(*this, L"BUTTON", L"Topper source...", BS_PUSHBUTTON,
                   IdTopperSettings),
               SW_HIDE);
    /* The source switch and, for translites, whether the list is filtered to
     * this game or shows the whole library. */
    add(*this, L"BUTTON", L"Show all Kiki artwork", BS_AUTOCHECKBOX | WS_TABSTOP,
        IdShowAllTranslites);
    add(*this, L"BUTTON", L"Retry Kiki artwork", BS_PUSHBUTTON | WS_TABSTOP,
        IdRetryTranslites);
    add(*this, L"STATIC", L"", SS_RIGHT | SS_NOPREFIX | SS_ENDELLIPSIS,
        IdAccount);
    add(*this, L"BUTTON", L"Sign out", BS_PUSHBUTTON, IdSignOut);
    add(*this, L"STATIC", L"", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS,
        IdMessage);

    add(*this, L"STATIC", L"Sign in to VPUniverse to download this backglass",
        SS_OWNERDRAW | SS_NOPREFIX, IdSignInTitle);
    add(*this, L"STATIC", L"Name or email", SS_LEFT | SS_CENTERIMAGE,
        IdNameLabel);
    add(*this, L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, IdName);
    add(*this, L"STATIC", L"Password", SS_LEFT | SS_CENTERIMAGE,
        IdPasswordLabel);
    add(*this, L"EDIT", L"",
        ES_AUTOHSCROLL | ES_PASSWORD | WS_BORDER | WS_TABSTOP, IdPassword);
    add(*this, L"STATIC",
        L"Gadget saves the session on this PC, protected by your Windows account. "
        L"Your password is never saved.",
        SS_LEFT | SS_NOPREFIX, IdSignInNote);
    add(*this, L"BUTTON", L"Sign in", BS_PUSHBUTTON, IdSignIn);
    add(*this, L"BUTTON", L"Cancel", BS_PUSHBUTTON, IdSignInCancel);
    for (int id : kSignInPanelControls) ShowWindow(GetDlgItem(window, id), SW_HIDE);
    ShowWindow(GetDlgItem(window, IdSignOut), SW_HIDE);
    dialog_chrome::watchButtons(window);
}

void State::createFonts() {
    HFONT previousTitle = titleFont;
    HFONT previousSmall = smallFont;
    HFONT previousLink = linkFont;
    HWND list = GetDlgItem(window, IdOptions);
    titleFont = derivedFont(list, FW_SEMIBOLD, 2);
    smallFont = derivedFont(list, FW_NORMAL, -1);
    linkFont = derivedFont(list, FW_NORMAL, 0, true);
    if (previousTitle) DeleteObject(previousTitle);
    if (previousSmall) DeleteObject(previousSmall);
    if (previousLink) DeleteObject(previousLink);
}

void State::layout() const {
    layoutMediaWindow(window, context.kind, signInVisible, context.sharedAccess);
}

void State::applyTheme() {
    if (!window || !brushes.updateDialog(context.launchpadPalette)) return;
    tool_chrome::applyFrame(window, brushes.theme());
    themed_list_box::apply(GetDlgItem(window, IdOptions), brushes.theme());
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW | RDW_NOERASE);
}

void State::togglePinned() {
    if (!window) return;
    pinPreferenceExplicit = true;
    tool_chrome::setPinned(window, !tool_chrome::pinned(window));
    InvalidateRect(GetDlgItem(window, IdPin), nullptr, FALSE);
    savePlacement();
}

void State::savePlacement() const {
    if (window && context.paths)
        tool_placement::save(window, *context.paths, kPlacementScope,
                             kPlacementKey, pinPreferenceExplicit);
}

void State::setMessage(const std::wstring &text) const {
    if (window)
        tool_chrome::setTextIfChanged(GetDlgItem(window, IdMessage), text.c_str());
}

void State::refreshInstalledStatus() {
    if (topperMode(*this)) {
        refreshTopperInstalledStatus(*this);
        return;
    }
    if (romMode(*this)) {
        refreshRomInstalledStatus(*this);
        return;
    }
    installedBackglass = installedBackglassMedia(context.tablePath);
    installedPath = installedBackglass.path;
    const bool installed = !installedPath.empty();
    const std::wstring text = installed
        ? L"Installed: " + displayPath(installedPath)
        : context.tablePath.empty()
            ? std::wstring(L"No table selected.")
            : std::wstring(L"No backglass installed for this table.");
    tool_chrome::setTextIfChanged(GetDlgItem(window, IdInstalledStatus),
                                  text.c_str());
    ShowWindow(GetDlgItem(window, IdShowFile),
               installedPath.empty() ? SW_HIDE : SW_SHOW);
    refreshActions();
    fillOptions(true);
}

void State::refreshAccount() {
    if (!downloading && !signingIn && !signInVisible) {
        const auto *selected = selectedOption();
        const auto provider = selected ? forum::providerForUrl(selected->pageUrl) : forum::Provider::VPUniverse;
        if (provider != forum::Provider::None && provider != session.provider()) {
            SetWindowTextW(GetDlgItem(window, IdName), L"");
            SetWindowTextW(GetDlgItem(window, IdPassword), L"");
            session = forum::Session(centralDataRoot(), provider);
            session.load();
        }
    }
    const std::wstring site = forum::providerName(session.provider());
    SetWindowTextW(GetDlgItem(window, IdSignInTitle),
                   (L"Sign in to " + site + L" to download this " +
                    mediaNoun(context.kind, false)).c_str());
    InvalidateRect(GetDlgItem(window, IdSignInTitle), nullptr, FALSE);
    const bool signedIn = session.signedIn();
    const std::wstring text = signedIn
        ? site + L": " + session.accountName()
        : L"Not signed in to " + site;
    tool_chrome::setTextIfChanged(GetDlgItem(window, IdAccount), text.c_str());
    ShowWindow(GetDlgItem(window, IdSignOut), signedIn ? SW_SHOW : SW_HIDE);
}

void State::refreshActions() const {
    refreshFeedback();
    const BackglassOption *selected = selectedOption();
    const bool idle = !downloading && !signingIn && !databaseLoading;
    EnableWindow(GetDlgItem(window, IdRefreshSpreadsheet), idle && !signInVisible);
    /* Which kind of row is selected decides what the buttons mean; there is
     * no mode, only the selection. */
    const TransliteOption *translite = selectedTranslite();
    const bool topperLive = context.kind == MediaKind::Topper &&
        (context.topperOnNow ? context.topperOnNow() : context.topperOn);
    if (context.kind == MediaKind::Topper)
        tool_chrome::setTextIfChanged(GetDlgItem(window, IdRemove),
                                      topperToggleLabel(topperLive));

    /* A typed search already reaches the whole library by keyword, so the
     * box has nothing to widen until the search is cleared. */
    EnableWindow(GetDlgItem(window, IdShowAllTranslites),
                 idle && libraryView() != LibraryView::Search);
    EnableWindow(GetDlgItem(window, IdRetryTranslites),
                 idle && !translitesLoading && !signInVisible);
    tool_chrome::setTextIfChanged(GetDlgItem(window, IdRetryTranslites),
        translitesLoading ? L"Loading Kiki artwork..." :
        translitesLoaded ? L"Refresh Kiki artwork" : L"Retry Kiki artwork");
    SendMessageW(GetDlgItem(window, IdShowAllTranslites), BM_SETCHECK,
                 showAllTranslites ? BST_CHECKED : BST_UNCHECKED, 0);

    if (translite) {
        if (translite->kikiTopper) {
            const bool active = kikiTopperActiveNow(*this);
            tool_chrome::setTextIfChanged(GetDlgItem(window, IdDownload),
                active ? L"Turn Kiki Topper Off" : L"Turn Kiki Topper On");
            EnableWindow(GetDlgItem(window, IdDownload), idle &&
                (active || (context.offerKikiTopper && context.kikiPromptBlocked.empty())));
        } else {
            EnableWindow(GetDlgItem(window, IdDownload),
                         idle && !context.tablePath.empty());
            tool_chrome::setTextIfChanged(GetDlgItem(window, IdDownload),
                mediaActionLabel(mediaAction(*this, *translite), context.kind));
        }
        EnableWindow(GetDlgItem(window, IdOpenPage), FALSE);
        tool_chrome::setTextIfChanged(GetDlgItem(window, IdOpenPage),
                                      L"Open page");
        EnableWindow(GetDlgItem(window, IdInstallFile),
                     idle && !context.tablePath.empty());
        EnableWindow(GetDlgItem(window, IdRemove),
                     idle && (!installedPath.empty() || topperLive));
        EnableWindow(GetDlgItem(window, IdSignIn), idle);
        EnableWindow(GetDlgItem(window, IdSignOut), idle);
        EnableWindow(GetDlgItem(window, IdOptions), idle && !signInVisible);
        EnableWindow(GetDlgItem(window, IdSearch), idle && !signInVisible);
        return;
    }
    const auto action = selected
        ? mediaAction(*this, *selected) : topper_media::Action::Install;
    tool_chrome::setTextIfChanged(GetDlgItem(window, IdDownload),
                                  mediaActionLabel(action, context.kind));
    /* Other hosts remain available through the browser. */
    EnableWindow(GetDlgItem(window, IdDownload),
                 selected && idle && !context.tablePath.empty() &&
                     (action == topper_media::Action::Remove ||
                      forum::providerForUrl(selected->pageUrl) != forum::Provider::None));
    EnableWindow(GetDlgItem(window, IdOpenPage), selected != nullptr);
    const std::wstring host = selected ? hostLabel(selected->pageUrl) : L"";
    tool_chrome::setTextIfChanged(
        GetDlgItem(window, IdOpenPage),
        (host.empty() ? L"Open page" : L"Open " + host).c_str());
    EnableWindow(GetDlgItem(window, IdInstallFile),
                 idle && !context.tablePath.empty());
    EnableWindow(GetDlgItem(window, IdRemove),
                 idle && (!installedPath.empty() || topperLive));
    EnableWindow(GetDlgItem(window, IdSignIn), idle);
    EnableWindow(GetDlgItem(window, IdSignOut), idle);
    EnableWindow(GetDlgItem(window, IdOptions), idle && !signInVisible);
    EnableWindow(GetDlgItem(window, IdSearch), idle && !signInVisible);
}

void State::refreshCatalogNote() const {
    std::wstring note;
    const std::wstring count = std::to_wstring(options.size());
    /* A ROM list is the exact set's, not the game's. */
    const std::wstring subject =
        romMode(*this) ? romInstallFileName(context.romName) : gameLabel();
    if (!searchMode()) {
        note = count + L" " + mediaNoun(context.kind, options.size() != 1) +
               L" listed by the Virtual Pinball Spreadsheet for " + subject;
    } else {
        const std::wstring quoted = L"'" + searchKeywords + L"'";
        if (searchSeeded) {
            note = L"No entry for " + subject + L" yet; " +
                   (options.empty() ? L"nothing matches " + quoted + L" either"
                                    : L"showing spreadsheet matches for " + quoted);
        } else if (options.empty()) {
            note = L"Nothing in the spreadsheet matches " + quoted;
        } else {
            note = count + (options.size() == 1 ? L" spreadsheet match for "
                                                : L" spreadsheet matches for ") +
                   quoted;
            if (options.size() >= kSearchResultLimit)
                note += L" (first " + std::to_wstring(kSearchResultLimit) + L")";
        }
    }
    if (!cacheNote.empty()) note = cacheNote + L" Â· " + note;
    tool_chrome::setTextIfChanged(GetDlgItem(window, IdCatalogNote), note.c_str());
}

void State::refreshSelectionMessage() const {
    if (const auto *row = selectedTranslite(); row && row->kikiTopper) {
        setMessage(!context.kikiPromptBlocked.empty() ? context.kikiPromptBlocked
            : L"Enable or disable this game's Kiki topper. Required artwork is downloaded when enabled.");
        return;
    }
    {
        const auto *drive = selectedTranslite();
        const auto *forum = selectedOption();
        const auto action = drive ? mediaAction(*this, *drive)
            : forum ? mediaAction(*this, *forum) : topper_media::Action::Install;
        if (action == topper_media::Action::Remove) {
            setMessage(topperMode(*this) ? L"This topper is installed. Remove topper clears its reference and removes the file when it is safe to do so."
                : romMode(*this) ? L"This ROM is installed. Remove ROM asks for confirmation before deleting it."
                : L"This backglass is installed. Remove backglass asks for confirmation before deleting it.");
            return;
        }
        if (action == topper_media::Action::Replace) {
            setMessage(L"A " + std::wstring(mediaNoun(context.kind, false)) +
                L" is already installed. This choice will replace it; any file overwrite requires confirmation.");
            return;
        }
    }
    const auto target = topperMode(*this)
        ? topper_media::iniPath(context.tablePath, context.folderNamedCompanions)
        : backglassPathFor(context.tablePath, context.folderNamedCompanions);
    const std::wstring stem = std::filesystem::path(target).stem().wstring();
    if (const TransliteOption *option = selectedTranslite()) {
        setMessage(stem.empty()
                       ? L"Choose this game's table first."
                       : L"Installs as " +
                             (topperMode(*this)
                                  ? topperLibraryInstallName(stem,
                                                             option->file.name)
                                  : stem + L".directb2s") +
                             L" beside your table.");
        return;
    }
    const BackglassOption *selected = selectedOption();
    if (!selected) return;
    std::wstring text;
    if (romMode(*this)) {
        /* Only the required set installs; a search hit for another set
         * can still be the right download when its page bundles the set. */
        const std::wstring set = romSetName(selected->version);
        text = _wcsicmp(set.c_str(), context.romName.c_str()) == 0
            ? L"Installs as " + romInstallFileName(context.romName) +
                  L" in pinmame\\roms beside your table."
            : L"Listed as " + set + L" for " + selected->gameName + L"; only " +
                  romInstallFileName(context.romName) +
                  L" can be installed, so this download must include it.";
    } else if (topperMode(*this) && searchMode()) {
        text = L"Made for " + selected->gameName +
               L"; its image or video will be installed beside your table.";
    } else if (searchMode()) {
        /* A search result may be made for another table entirely; say so,
         * and say what it will be called, before the user installs it. */
        text = L"Made for " + selected->gameName +
               (stem.empty() ? L"."
                             : L"; it will be installed as " +
                                   installTargetName(context.kind, stem) +
                                   L" beside your table.");
    }
    if (forum::providerForUrl(selected->pageUrl) == forum::Provider::None) {
        if (!text.empty()) text += L" ";
        text += L"Download it from " + hostLabel(selected->pageUrl) +
                L" in your browser, then Install a downloaded file...";
    }
    /* The lazily fetched page summary; absent until its worker reports. */
    const auto detail = pageDetails.find(selected->pageUrl);
    if (detail != pageDetails.end() && !detail->second.empty()) {
        if (!text.empty()) text += L" ";
        text += detail->second;
    }
    setMessage(text);
}

void State::showSignInPanel(bool visible) {
    if (signInVisible == visible) return;
    signInVisible = visible;
    if (visible) {
        signInHiddenControls.clear();
        for (int id = IdSearch; id <= IdTopperSettings; ++id) {
            const auto control = GetDlgItem(window, id);
            if (GetWindowLongPtrW(control, GWL_STYLE) & WS_VISIBLE) {
                signInHiddenControls.push_back(id);
                ShowWindow(control, SW_HIDE);
            }
        }
    } else {
        for (int id : signInHiddenControls) ShowWindow(GetDlgItem(window, id), SW_SHOW);
        signInHiddenControls.clear();
    }
    for (int id : kSignInPanelControls)
        ShowWindow(GetDlgItem(window, id), visible ? SW_SHOW : SW_HIDE);
    if (!visible) SetWindowTextW(GetDlgItem(window, IdPassword), L"");
    layout();
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_ERASE);
    refreshActions();
    if (visible) SetFocus(GetDlgItem(window, IdName));
}

std::size_t State::rowCount() const {
    return translites.size() + options.size();
}

/* One list, Kiki's own artwork first. The two kinds are told apart by row
 * index alone: everything below translites.size() is a translite, the rest
 * is the spreadsheet. Each accessor returns null for the other kind, so the
 * existing "if (!selected) return;" guards keep working unchanged. */
void State::fillOptions(bool preserveSelection) {
    HWND list = GetDlgItem(window, IdOptions);
    const auto selection = preserveSelection ? SendMessageW(list, LB_GETCURSEL, 0, 0) : 0;
    const auto top = preserveSelection ? SendMessageW(list, LB_GETTOPINDEX, 0, 0) : 0;
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (const TransliteOption &option : translites) {
        std::wstring label = option.kikiTopper ? option.variantLabel
                                              : option.family + L" " + option.variantLabel;
        SendMessageW(list, LB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(label.c_str()));
    }
    for (const BackglassOption &option : options) {
        std::wstring label = option.gameName + L" " + option.version;
        if (mediaAction(*this, option) == topper_media::Action::Remove)
            label += std::wstring(L" Â· ") + topper_media::kInstalledLabel;
        SendMessageW(list, LB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(label.c_str()));
    }
    if (rowCount() > 0) {
        SendMessageW(list, LB_SETCURSEL,
                     selection >= 0 && static_cast<std::size_t>(selection) < rowCount() ? selection : 0, 0);
        if (preserveSelection && top >= 0) SendMessageW(list, LB_SETTOPINDEX, top, 0);
    }
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list, nullptr, TRUE);
    refreshActions();
}

const TransliteOption *State::selectedTranslite() const {
    const LRESULT index = SendMessageW(GetDlgItem(window, IdOptions),
                                       LB_GETCURSEL, 0, 0);
    if (index == LB_ERR || index < 0 ||
        static_cast<std::size_t>(index) >= translites.size())
        return nullptr;
    return &translites[static_cast<std::size_t>(index)];
}

/* A translite row is deliberately plainer than a spreadsheet row: there is
 * no author, version, host or feature set to show, because the artwork is
 * Kiki's own and the backglass is built here rather than downloaded. */
void State::drawTransliteRow(const DRAWITEMSTRUCT *item) {
    if (!item) return;
    const tool_theme::Theme &theme = brushes.theme();
    picker_card::background(*item, theme);
    if (item->itemID == static_cast<UINT>(-1) ||
        item->itemID >= translites.size())
        return;
    // Decoding the thumbnail can dispatch messages that refresh this list.
    const TransliteOption option = translites[item->itemID];
    HWND list = item->hwndItem;

    const RECT card = picker_card::draw(*item, theme);

    const std::wstring preview = translitePreviewKey(option.file.id);
    RECT well{card.left + scaled(list, 10), card.top + scaled(list, 8),
              card.left + scaled(list, 10 + kThumbnailWidth),
              card.bottom - scaled(list, 8)};
    picker_card::preview(*item, well, theme);
    InflateRect(&well, -scaled(list, 3), -scaled(list, 3));
    if (!thumbnails.draw(item->hDC, well, preview)) {
        /* A video row has no decodable preview; fetching megabytes to learn
         * that would waste the worker, so only images are requested. */
        const bool image = isTransliteImage(option.file.name);
        if (image) requestTransliteThumbnail(option.file.id);
        SetBkMode(item->hDC, TRANSPARENT);
        SetTextColor(item->hDC, theme.muted);
        HGDIOBJ previous = smallFont ? SelectObject(item->hDC, smallFont) : nullptr;
        drawClipped(item->hDC, option.kikiTopper ? L"Kiki Topper" : !image ? L"Video"
                        : thumbnailsFinished.count(preview)
                            ? L"Preview unavailable" : L"Loading preview",
                    well, DT_CENTER | DT_VCENTER);
        if (previous) SelectObject(item->hDC, previous);
    }

    SetBkMode(item->hDC, TRANSPARENT);
    const int textLeft = well.right + scaled(list, 14);
    const int textRight = card.right - scaled(list, 12);
    const int lineHeight = scaled(list, 22);
    int lineTop = card.top + scaled(list, 12);

    /* Line 1: the variant, which is what distinguishes one row from the
     * next; the family only needs saying when it is not this game's. */
    {
        HGDIOBJ previous = titleFont ? SelectObject(item->hDC, titleFont) : nullptr;
        SetTextColor(item->hDC, theme.text);
        std::wstring title = option.variantLabel.empty()
                                 ? option.family
                                 : option.variantLabel;
        if (libraryView() != LibraryView::ThisGame)
            title = option.family +
                    (option.variantLabel.empty() ? L"" : L"  Â·  " + option.variantLabel);
        drawClipped(item->hDC, title,
                    RECT{textLeft, lineTop, textRight, lineTop + lineHeight},
                    DT_LEFT | DT_VCENTER);
        if (previous) SelectObject(item->hDC, previous);
    }
    lineTop += lineHeight;

    SetTextColor(item->hDC, theme.muted);
    HGDIOBJ previous = smallFont ? SelectObject(item->hDC, smallFont) : nullptr;
    std::wstring kindText = topperMode(*this)
        ? (isTopperLibraryVideo(option.file.name) ? L"Kiki topper video"
                                                  : L"Kiki topper image")
        : L"Kiki translite";
    const std::wstring extension = fileExtensionLabel(option.file.name);
    if (!option.kikiTopper && !extension.empty()) kindText += L" Â· " + extension;
    if (!option.kikiTopper && option.matchesEdition) kindText += L" Â· matches this edition";
    if (option.kikiTopper) kindText = L"Interactive Kiki Topper";
    int kindLeft = textLeft;
    SetTextColor(item->hDC, theme.muted);
    drawClipped(item->hDC, kindText,
                RECT{kindLeft, lineTop, textRight, lineTop + lineHeight},
                DT_LEFT | DT_VCENTER);
    lineTop += lineHeight;
    drawClipped(item->hDC, option.kikiTopper
                    ? (kikiTopperActiveNow(*this) ? L"On" : L"Off") : option.file.name,
                RECT{textLeft, lineTop, textRight, lineTop + lineHeight},
                DT_LEFT | DT_VCENTER);
    if (previous) SelectObject(item->hDC, previous);
}

const BackglassOption *State::selectedOption() const {
    const LRESULT index = SendMessageW(GetDlgItem(window, IdOptions),
                                       LB_GETCURSEL, 0, 0);
    if (index == LB_ERR || index < 0) return nullptr;
    const std::size_t row = static_cast<std::size_t>(index);
    if (row < translites.size()) return nullptr;  // a Kiki row
    const std::size_t offset = row - translites.size();
    if (offset >= options.size()) return nullptr;
    return &options[offset];
}

const BackglassOption *State::optionWithFileId(const std::wstring &fileId) const {
    for (const BackglassOption &option : options)
        if (option.fileId == fileId) return &option;
    return nullptr;
}

void State::drawOptionRow(const DRAWITEMSTRUCT *item) {
    if (!item) return;
    const tool_theme::Theme &theme = brushes.theme();
    picker_card::background(*item, theme);
    if (item->itemID == static_cast<UINT>(-1) ||
        item->itemID < translites.size() ||
        item->itemID - translites.size() >= options.size())
        return;
    const BackglassOption option = options[item->itemID - translites.size()];
    HWND list = item->hwndItem;

    const RECT card = picker_card::draw(*item, theme);

    /* Thumbnail well at the left; the image arrives later from a worker. */
    RECT well{card.left + scaled(list, 10), card.top + scaled(list, 8),
              card.left + scaled(list, 10 + kThumbnailWidth),
              card.bottom - scaled(list, 8)};
    picker_card::preview(*item, well, theme);
    InflateRect(&well, -scaled(list, 3), -scaled(list, 3));
    if (!thumbnails.draw(item->hDC, well, option.thumbnailUrl)) {
        requestThumbnail(option.thumbnailUrl);
        SetBkMode(item->hDC, TRANSPARENT);
        SetTextColor(item->hDC, theme.muted);
        HGDIOBJ previous = smallFont ? SelectObject(item->hDC, smallFont) : nullptr;
        drawClipped(item->hDC,
                    option.thumbnailUrl.empty() ? L"No preview" : L"Loading preview",
                    well, DT_CENTER | DT_VCENTER);
        if (previous) SelectObject(item->hDC, previous);
    }

    SetBkMode(item->hDC, TRANSPARENT);
    const int textLeft = well.right + scaled(list, 14);
    const int textRight = card.right - scaled(list, 12);
    const int lineHeight = scaled(list, 22);
    int lineTop = card.top + scaled(list, 8);

    /* Line 1: the game (and, for a search hit, which manufacturer's and
     * year's, since it may not be the selected game at all) with the
     * update date at the right. */
    const std::wstring date = isoDate(option.updatedAtMs);
    int dateWidth = 0;
    if (!date.empty()) {
        HGDIOBJ previous = smallFont ? SelectObject(item->hDC, smallFont) : nullptr;
        SIZE size{};
        GetTextExtentPoint32W(item->hDC, date.c_str(), static_cast<int>(date.size()), &size);
        dateWidth = size.cx + scaled(list, 8);
        SetTextColor(item->hDC, theme.muted);
        drawClipped(item->hDC, date,
                    RECT{textRight - size.cx, lineTop, textRight, lineTop + lineHeight},
                    DT_RIGHT | DT_VCENTER);
        if (previous) SelectObject(item->hDC, previous);
    }
    {
        HGDIOBJ previous = titleFont ? SelectObject(item->hDC, titleFont) : nullptr;
        SetTextColor(item->hDC, theme.text);
        std::wstring title = option.gameName;
        if (searchMode()) {
            std::wstring origin = option.manufacturer;
            if (option.gameYear) origin += (origin.empty() ? L"" : L" ") +
                                           std::to_wstring(option.gameYear);
            if (!origin.empty()) title += L" (" + origin + L")";
        }
        drawClipped(item->hDC, title,
                    RECT{textLeft, lineTop, textRight - dateWidth, lineTop + lineHeight},
                    DT_LEFT | DT_VCENTER);
        if (previous) SelectObject(item->hDC, previous);
    }
    lineTop += lineHeight;

    /* Line 2: the version, then the authors, in the same place whichever
     * mode filled the list, so rows read alike across searches. */
    SetTextColor(item->hDC, theme.muted);
    std::wstring credit = option.authors.empty()
        ? std::wstring(L"Unknown author")
        : L"by " + joined(option.authors, L", ");
    /* A ROM row's version column is its set name, shown as the file it is. */
    if (!option.version.empty())
        credit = (romMode(*this) ? romInstallFileName(romSetName(option.version))
                                 : L"v" + option.version) +
                 L"  Â·  " + credit;
    drawClipped(item->hDC, credit,
                RECT{textLeft, lineTop, textRight, lineTop + lineHeight},
                DT_LEFT | DT_VCENTER);
    lineTop += lineHeight;

    /* Line 3: the host chip, feature chips, then the comment. Keep these secondary to the title. */
    int chipLeft = textLeft;
    {
        HGDIOBJ previous = smallFont ? SelectObject(item->hDC, smallFont) : nullptr;
        if (mediaAction(*this, option) == topper_media::Action::Remove)
            chipLeft = drawInstalledChip(item->hDC, list, chipLeft, textRight, lineTop, lineHeight);
        const std::wstring host = hostLabel(option.pageUrl);
        if (!host.empty())
            chipLeft = drawChip(item->hDC, list, host, chipLeft, textRight,
                                lineTop, lineHeight,
                                ChipColors{theme.well, theme.edge, theme.text});
        for (const std::wstring &feature : option.features) {
            const int next = drawChip(
                item->hDC, list, featureLabel(feature), chipLeft, textRight,
                lineTop, lineHeight,
                ChipColors{theme.well, theme.edge, theme.text});
            if (next == chipLeft) break;
            chipLeft = next;
        }
        SetTextColor(item->hDC, theme.muted);
        drawClipped(item->hDC, option.comment,
                    RECT{chipLeft + (chipLeft > textLeft ? scaled(list, 4) : 0), lineTop,
                         textRight, lineTop + lineHeight},
                    DT_LEFT | DT_VCENTER);
        if (previous) SelectObject(item->hDC, previous);
    }
}

void State::drawLinkButton(const DRAWITEMSTRUCT *item) const {
    if (!item) return;
    const tool_theme::Theme &theme = brushes.theme();
    HBRUSH backdrop = CreateSolidBrush(theme.background);
    FillRect(item->hDC, &item->rcItem, backdrop);
    DeleteObject(backdrop);
    /* A link, not a button: bare underlined accent text that dims while
     * pressed. */
    const bool pressed = (item->itemState & ODS_SELECTED) != 0;
    SetBkMode(item->hDC, TRANSPARENT);
    SetTextColor(item->hDC, pressed ? theme.muted : theme.accent);
    HGDIOBJ previous = linkFont ? SelectObject(item->hDC, linkFont) : nullptr;
    wchar_t label[64]{};
    GetWindowTextW(item->hwndItem, label, static_cast<int>(std::size(label)));
    RECT bounds = item->rcItem;
    DrawTextW(item->hDC, label, -1, &bounds,
              DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    if (previous) SelectObject(item->hDC, previous);
    if (item->itemState & ODS_FOCUS) DrawFocusRect(item->hDC, &bounds);
}

}  // namespace kiki::native::backglass
