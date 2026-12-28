#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "modules/workspace/shell/PickerCard.h"
#include "platform/windows/style/ControlSurface.h"
#include "IcPlayerWindowDetail.h"
#include "platform/windows/WindowRedrawBatch.h"
#include "platform/windows/style/Style.h"

#include "platform/windows/dialogs/Notice.h"

#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>


namespace kiki::native::ic_player_window {
namespace {

/* RRGGBB text <-> COLORREF for the color dialog; invalid text is the
 * runtime's default badge blue. */
COLORREF colorRefFromHex(const std::string &hex) {
    if (!detail::insiderColorIsHex(hex)) return kiki::native::ui_style::color::link;
    const unsigned value = static_cast<unsigned>(std::stoul(hex, nullptr, 16));
    return RGB((value >> 16) & 0xff, (value >> 8) & 0xff, value & 0xff);
}

std::string hexFromColorRef(COLORREF color) {
    char text[8]{};
    snprintf(text, sizeof(text), "%02X%02X%02X", GetRValue(color),
             GetGValue(color), GetBValue(color));
    return text;
}

std::wstring controlText(HWND control) {
    const int length = GetWindowTextLengthW(control);
    std::wstring value(static_cast<std::size_t>(std::max(0, length)) + 1,
                       L'\0');
    GetWindowTextW(control, value.data(), length + 1);
    value.resize(static_cast<std::size_t>(std::max(0, length)));
    return value;
}

std::wstring listLabel(const ic::Player &player, bool active) {
    std::wstring label = wide(ic::identityOf(player).name);
    if (label.empty()) label = wide(player.text("id"));
    if (active) label += L" (active)";
    return label;
}

const ic::Player *playerAt(const ic::PlayerStore &store, int index) {
    return index >= 0 &&
                   static_cast<std::size_t>(index) < store.players().size()
        ? &store.players()[static_cast<std::size_t>(index)]
        : nullptr;
}

const detail::EmbeddedInsiderAvatar *displayAvatar(
        const std::vector<detail::EmbeddedInsiderAvatar> &avatars, const std::string &name) {
    if (avatars.empty()) return nullptr;
    const auto item = std::find_if(avatars.begin(), avatars.end(),
        [&](const auto &candidate) { return candidate.name == name; });
    return item == avatars.end() ? &avatars.front() : &*item;
}

}  // namespace

std::wstring Window::Impl::path() const {
    return paths
        ? joinPath(paths->configDirectory, L"insider-connected-players.json")
        : std::wstring();
}

ic::Player *Window::Impl::selectedPlayer() {
    return const_cast<ic::Player *>(playerAt(store, selected));
}

void Window::Impl::refillList(int select) {
    HWND list = GetDlgItem(window, IdPlayers);
    const WindowRedrawBatch redraw(list);
    changingSelection = true;
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (const ic::Player &player : store.players()) {
        const std::wstring label = listLabel(
            player, player.text("id") == store.activePlayerId());
        SendMessageW(list, LB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(label.c_str()));
    }
    if (!store.players().empty()) {
        select = std::clamp(select, 0,
                            static_cast<int>(store.players().size()) - 1);
        SendMessageW(list, LB_SETCURSEL, select, 0);
    } else {
        select = -1;
    }
    changingSelection = false;
    selected = select;
    loadFields();
}

void Window::Impl::loadFields() const {
    const ic::Player *player = playerAt(store, selected);
    for (std::size_t index = 0; index < kFields.size(); ++index) {
        const std::wstring value =
            player ? wide(player->text(kFields[index].key)) : std::wstring();
        HWND edit = GetDlgItem(window, fieldEditId(index));
        SetWindowTextW(edit, value.c_str());
        EnableWindow(edit, player != nullptr);
    }
    for (int id : {IdEdit, IdRemove})
        EnableWindow(GetDlgItem(window, id), player != nullptr);
    for (int id : {IdSave, IdActivate, IdLogIn, IdRegenerate, IdAvatar,
                   IdColor})
        EnableWindow(GetDlgItem(window, id), player != nullptr);
    const_cast<Window::Impl *>(this)->loadProfileFields();
}

void Window::Impl::showScreen(Screen screen) {
    const WindowRedrawBatch redraw(window, true, RDW_NOERASE);
    addingPlayer = screen == Screen::NewPlayer;
    editingPlayer = screen == Screen::EditPlayer;
    const bool landing = screen == Screen::Players;
    const auto show = [this](int id, bool visible) {
        ShowWindow(GetDlgItem(window, id), visible ? SW_SHOWNA : SW_HIDE);
    };
    for (int id : {IdActivePlayerHint, IdIcOnline, IdRuntimeOverrideWarning,
                   IdNew, IdEdit, IdRemove, IdRecover, IdActivate, IdLogIn, IdMonitor})
        show(id, landing);
    show(IdPlayers, landing && !store.players().empty());
    show(IdEmpty, landing && store.players().empty());
    for (std::size_t index = 0; index < kFields.size(); ++index) {
        show(fieldLabelId(index), !landing);
        show(fieldEditId(index), !landing);
    }
    for (int id : {IdAvatarLabel, IdAvatar, IdColorLabel, IdColor, IdPreview,
                   IdLoginHeading, IdSave, IdCancel})
        show(id, !landing);
    for (int id : {IdHotkeyLabel, IdHotkey, IdScannerLabel, IdScanner, IdRegenerate})
        show(id, addingPlayer);
    for (int id : {IdOpenPlayerFile, IdOpenGameData, IdIdentitySafetyNotice})
        show(id, editingPlayer);
    tool_chrome::setTextIfChanged(GetDlgItem(window, IdSave),
                                  editingPlayer ? L"Save changes" : L"Save player");
    layout();
    InvalidateRect(window, nullptr, FALSE);
}

void Window::Impl::refreshGallery() {
    if (!window || !paths) return;
    const HWND combo = GetDlgItem(window, IdAvatar);
    const auto previous = selectedAvatar();
    std::wstring error;
    if (!detail::availableInsiderAvatars(instance, paths->dataRoot,
            selectedGameStatePath ? *selectedGameStatePath : std::wstring(), &avatars, &error))
        avatars.clear();
    const WindowRedrawBatch redraw(combo);
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (const auto &entry : avatars) {
        const auto index = SendMessageW(combo, CB_ADDSTRING, 0,
            reinterpret_cast<LPARAM>(wide(entry.name).c_str()));
        if (entry.name == previous || (previous.empty() && index == 0))
            SendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(index), 0);
    }
    EnableWindow(combo, !avatars.empty());
    gallery = insider_artwork::inspect(paths->dataRoot, {insider_artwork::Kind::Avatars, {}});
    const HWND button = GetDlgItem(window, IdDownloadAvatars);
    tool_chrome::setTextIfChanged(button, gallery.complete() ? L"Avatars installed" :
        gallery.installed ? L"Manage avatars" : L"Download avatars");
    EnableWindow(button, static_cast<bool>(downloadAvatars));
    InvalidateRect(button, nullptr, TRUE);
    releasePreview();
    if (HWND preview = GetDlgItem(window, IdPreview)) InvalidateRect(preview, nullptr, TRUE);
    if (HWND list = GetDlgItem(window, IdPlayers)) InvalidateRect(list, nullptr, TRUE);
}

void Window::Impl::loadProfileFields() {
    const ic::Player *player = playerAt(store, selected);
    const std::string avatar = player ? player->text("avatar") : std::string();
    HWND combo = GetDlgItem(window, IdAvatar);
    int selection = avatar.empty() && !avatars.empty() ? 0 : -1;
    for (std::size_t index = 0; index < avatars.size(); ++index)
        if (avatars[index].name == avatar) selection = static_cast<int>(index);
    SendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(selection), 0);
    if (settings) {
        SetWindowTextW(GetDlgItem(window, IdHotkey),
                       L"Options > Keybindings");
        SetWindowTextW(GetDlgItem(window, IdScanner),
                       settings->loginScannerPort.c_str());
    }
    releasePreview();
    InvalidateRect(GetDlgItem(window, IdPreview), nullptr, TRUE);
}

void Window::Impl::captureProfile() {
    ic::Player *player = selectedPlayer();
    if (!player) return;
    player->setText("avatar", selectedAvatar());
}

std::string Window::Impl::selectedAvatar() const {
    const auto selection = SendMessageW(GetDlgItem(window, IdAvatar), CB_GETCURSEL, 0, 0);
    if (selection >= 0 && static_cast<std::size_t>(selection) < avatars.size())
        return avatars[static_cast<std::size_t>(selection)].name;
    // Do not erase an unavailable legacy choice when editing a player's name.
    const auto *player = playerAt(store, selected);
    return player ? player->text("avatar") : std::string();
}

void Window::Impl::avatarChanged() {
    releasePreview();
    InvalidateRect(GetDlgItem(window, IdPreview), nullptr, TRUE);
    setStatus(L"Save the profile to keep the new avatar.");
}

void Window::Impl::chooseColor() {
    ic::Player *player = selectedPlayer();
    if (!player) return;
    static COLORREF custom[16]{};
    CHOOSECOLORW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window;
    dialog.rgbResult = colorRefFromHex(player->text("background_color_rgb"));
    dialog.lpCustColors = custom;
    dialog.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorW(&dialog)) return;
    player->setText("background_color_rgb", hexFromColorRef(dialog.rgbResult));
    InvalidateRect(GetDlgItem(window, IdPreview), nullptr, TRUE);
    setStatus(L"Player color changed. Save your changes to keep it.");
}

/* The serial port of a barcode reader in RS-232 mode. Reading the scanner
 * here rather than as a keyboard is what keeps scanned characters out of
 * the table that has focus. */
void Window::Impl::applyScannerPort() {
    if (!settings || !paths) return;
    std::wstring value = controlText(GetDlgItem(window, IdScanner));
    while (!value.empty() && std::iswspace(value.back())) value.pop_back();
    while (!value.empty() && std::iswspace(value.front())) value.erase(0, 1);
    if (value == settings->loginScannerPort) return;
    settings->loginScannerPort = value;
    std::wstring error;
    if (!workbench::saveSettings(*paths, *settings, &error)) {
        setStatus(L"The scanner port was not saved: " + error);
        return;
    }
    setStatus(value.empty()
                  ? L"Login scanner disabled."
                  : L"Login scanner set to " + value +
                        L". Scanning a player's QR logs them in whatever "
                        L"window has the keyboard.");
}

void Window::Impl::releasePreview() {
    previewImage.reset();
    if (previewStream) previewStream->Release();
    previewStream = nullptr;
    previewAvatar.clear();
}

/* The badge as the login strip paints it: the avatar glyph over a filled
 * circle of the player's color. */
void Window::Impl::drawPreview(const DRAWITEMSTRUCT *item) {
    const ic::Player *player = playerAt(store, selected);
    const tool_theme::Theme &theme = brushes.theme();
    HBRUSH backdrop = CreateSolidBrush(theme.background);
    FillRect(item->hDC, &item->rcItem, backdrop);
    DeleteObject(backdrop);
    const auto *entry = player && gdiplusToken ? displayAvatar(avatars, selectedAvatar()) : nullptr;
    if (!entry) releasePreview();
    if (!player || !gdiplusToken) return;
    if (entry && previewAvatar != entry->name) {
        releasePreview();
        previewStream = detail::openInsiderAvatarStream(instance, *entry);
        if (previewStream)
            previewImage = std::make_unique<Gdiplus::Image>(previewStream, FALSE);
        previewAvatar = entry->name;
    }
    Gdiplus::Graphics graphics(item->hDC);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics.SetInterpolationMode(
        Gdiplus::InterpolationModeHighQualityBicubic);
    const COLORREF color =
        colorRefFromHex(player->text("background_color_rgb"));
    Gdiplus::SolidBrush badge(Gdiplus::Color(255, GetRValue(color),
                                             GetGValue(color),
                                             GetBValue(color)));
    const int size = std::min(item->rcItem.right - item->rcItem.left,
                              item->rcItem.bottom - item->rcItem.top);
    const int left = item->rcItem.left +
                     (item->rcItem.right - item->rcItem.left - size) / 2;
    const int top = item->rcItem.top +
                    (item->rcItem.bottom - item->rcItem.top - size) / 2;
    graphics.FillEllipse(&badge, left, top, size, size);
    if (previewImage && previewImage->GetLastStatus() == Gdiplus::Ok) {
        const int inset = size / 6;
        graphics.DrawImage(previewImage.get(),
                           Gdiplus::Rect(left + inset, top + inset,
                                         size - inset * 2, size - inset * 2));
    }
}

// Each player is a trading card: a colour stripe and a framed portrait in
// the player's own colour, the name as the headline, the identity facts as
// the stat line, and an ACTIVE ribbon on the player the games boot as.
void Window::Impl::drawPlayerRow(const DRAWITEMSTRUCT *item) const {
    if (!item) return;
    const tool_theme::Theme &theme = brushes.theme();
    picker_card::background(*item, theme);
    if (item->itemID == static_cast<UINT>(-1)) return;
    const ic::Player *player = playerAt(store, static_cast<int>(item->itemID));
    if (!player) return;
    const HWND list = item->hwndItem;
    const auto px = [&](int logical) { return tool_chrome::scaled(list, logical); };

    const RECT card = picker_card::draw(*item, theme);
    const bool active = player->text("id") == store.activePlayerId();
    const COLORREF playerColor =
        colorRefFromHex(player->text("background_color_rgb"));

    const auto fill = (item->itemState & ODS_SELECTED) ? theme.buttonPressed : theme.panel;
    const int frameSize = px(58);
    const int frameLeft = card.left + px(14);
    const int frameTop = card.top + (card.bottom - card.top - frameSize) / 2;
    if (gdiplusToken) {
        Gdiplus::Graphics graphics(item->hDC);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        graphics.SetInterpolationMode(
            Gdiplus::InterpolationModeHighQualityBicubic);
        const Gdiplus::Color tint(255, GetRValue(playerColor),
                                  GetGValue(playerColor),
                                  GetBValue(playerColor));
        // Portrait frame in the player's colour with a light border.
        Gdiplus::GraphicsPath frame;
        const int corner = px(12);
        const Gdiplus::Rect bounds(frameLeft, frameTop, frameSize, frameSize);
        frame.AddArc(bounds.X, bounds.Y, corner, corner, 180, 90);
        frame.AddArc(bounds.GetRight() - corner, bounds.Y, corner, corner, 270, 90);
        frame.AddArc(bounds.GetRight() - corner, bounds.GetBottom() - corner,
                     corner, corner, 0, 90);
        frame.AddArc(bounds.X, bounds.GetBottom() - corner, corner, corner, 90, 90);
        frame.CloseFigure();
        Gdiplus::SolidBrush frameBrush(tint);
        graphics.FillPath(&frameBrush, &frame);
        Gdiplus::Pen frameEdge(Gdiplus::Color(140, 255, 255, 255),
                               static_cast<Gdiplus::REAL>(std::max(1, px(2))));
        graphics.DrawPath(&frameEdge, &frame);
        if (const auto *entry = displayAvatar(avatars, player->text("avatar"))) {
            IStream *stream = detail::openInsiderAvatarStream(instance, *entry);
            if (stream) {
                {
                    Gdiplus::Image image(stream, FALSE);
                    if (image.GetLastStatus() == Gdiplus::Ok) {
                        const int inset = frameSize / 7;
                        graphics.DrawImage(
                            &image,
                            Gdiplus::Rect(frameLeft + inset, frameTop + inset,
                                          frameSize - inset * 2,
                                          frameSize - inset * 2));
                    }
                }
                stream->Release();
            }
        }
    }

    std::wstring name = wide(ic::identityOf(*player).name);
    if (name.empty()) name = wide(player->text("id"));
    const std::wstring initials = wide(player->text("initials"));
    const bool hasCode = !player->text("code").empty();
    std::wstring facts = initials.empty() ? L"No initials" : initials;
    facts += hasCode ? L"  ·  Login code ready" : L"  ·  No login code";

    const int ribbonWidth = active ? px(74) : 0;
    const int textLeft = frameLeft + frameSize + px(16);
    const int textRight = card.right - px(14) - ribbonWidth;
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(list, WM_GETFONT, 0, 0));
    HFONT headline = nullptr;
    if (LOGFONTW logicalFont{};
        font && GetObjectW(font, sizeof(logicalFont), &logicalFont)) {
        logicalFont.lfWeight = FW_SEMIBOLD;
        logicalFont.lfHeight = -px(16);
        headline = CreateFontIndirectW(&logicalFont);
    }
    SetBkMode(item->hDC, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(item->hDC, headline ? headline : font);
    SetTextColor(item->hDC, theme.text);
    RECT nameBounds{textLeft, card.top + px(16), textRight, card.top + px(44)};
    DrawTextW(item->hDC, name.c_str(), -1, &nameBounds,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS |
                  DT_NOPREFIX);
    SelectObject(item->hDC, font);
    SetTextColor(item->hDC, theme.muted);
    RECT factsBounds{textLeft, card.top + px(46), textRight, card.top + px(68)};
    DrawTextW(item->hDC, facts.c_str(), -1, &factsBounds,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS |
                  DT_NOPREFIX);
    if (active) {
        const int center = (card.top + card.bottom) / 2;
        RECT ribbon{card.right - px(84), center - px(12), card.right - px(14), center + px(12)};
        ui_style::drawPanel(item->hDC, ribbon, GetDpiForWindow(list), fill,
                            theme.well, theme.edge, ribbon.bottom - ribbon.top);
        SetTextColor(item->hDC, theme.text);
        DrawTextW(item->hDC, L"ACTIVE", -1, &ribbon,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(item->hDC, oldFont);
    if (headline) DeleteObject(headline);
    if (item->itemState & ODS_FOCUS) {
        RECT focus = card;
        InflateRect(&focus, -px(3), -px(3));
        DrawFocusRect(item->hDC, &focus);
    }
}

bool Window::Impl::captureName(std::wstring *error) {
    ic::Player *player = selectedPlayer();
    if (!player) return true;
    const std::wstring name = controlText(GetDlgItem(window, fieldEditId(0)));
    if (name.find_first_not_of(L" \t") == std::wstring::npos) {
        if (error) *error = L"Give the player a name before saving.";
        return false;
    }
    if (!ic::setPlayerInitials(player, utf8(controlText(GetDlgItem(window, fieldEditId(3)))))) {
        if (error) *error = L"Use up to three letters or numbers for initials.";
        return false;
    }
    /* The game shows display_name; label keeps older readers in step. */
    player->setText("display_name", utf8(name));
    player->setText("label", utf8(name));
    return true;
}

bool Window::Impl::assignIdentity(ic::Player *player, std::wstring *error) {
    ic::LocalIdentity identity;
    if (!player || !ic::generateLocalIdentity(&identity, error)) return false;
    player->setText("user_uuid", std::move(identity.userUuid));
    player->setText("code", std::move(identity.loginCode));
    return true;
}

bool Window::Impl::persist(std::wstring *error) {
    return store.save(path(), error);
}

std::wstring Window::Impl::pushIdentityStatus(const ic::Player &player) const {
    const ic::Identity identity = ic::identityOf(player);
    const std::wstring name = wide(identity.name);
    if (player.text("id") != store.activePlayerId())
        return L"Saved " + name + L". Choose Set as active to make it the active player.";
    if (!session || session->state().mode == advanced_session::Mode::None)
        return name + L" is the active player and applies when a ROM starts.";
    std::wstring error;
    if (session->setPlayerIdentity(identity.uuid, identity.name, &error,
                                   identity.avatar, identity.color))
        return name + L" is the active player; the running game sees it at its next login.";
    return name + L" is the active player. " + error;
}

void Window::Impl::loadStore() {
    std::wstring error;
    if (!store.load(path(), &error)) {
        showScreen(Screen::Players);
        setStatus(error);
        return;
    }
    refillList(0);
    showScreen(Screen::Players);
    setStatus(store.players().empty()
        ? L"Use Recover or import to bring back players from another installation."
        : L"Select a player to log in, or double-click a profile to edit it.");
}

void Window::Impl::selectPlayer(int next) {
    if (changingSelection || next == selected) return;
    selected = next;
    loadFields();
    InvalidateRect(GetDlgItem(window, IdPlayers), nullptr, FALSE);
}

void Window::Impl::beginNewPlayer() {
    std::wstring error;
    int suffix = static_cast<int>(store.players().size()) + 1;
    std::string id;
    do id = "player-" + std::to_string(suffix++);
    while (store.find(id));
    const std::string name = "Player " + std::to_string(suffix - 1);
    ic::Player &player = store.add(id, name);
    draftPlayerId = id;
    player.setText("display_name", name);
    if (!assignIdentity(&player, &error)) {
        store.remove(id);
        draftPlayerId.clear();
        setStatus(error);
        return;
    }
    refillList(static_cast<int>(store.players().size()) - 1);
    showScreen(Screen::NewPlayer);
    HWND nameEdit = GetDlgItem(window, fieldEditId(0));
    SetFocus(nameEdit);
    SendMessageW(nameEdit, EM_SETSEL, 0, -1);
    setStatus(L"Save this player to use the profile in games.");
}

void Window::Impl::beginEditPlayer() {
    if (!selectedPlayer()) {
        setStatus(L"Select a player to edit.");
        return;
    }
    loadFields();
    showScreen(Screen::EditPlayer);
    HWND nameEdit = GetDlgItem(window, fieldEditId(0));
    SetFocus(nameEdit);
    SendMessageW(nameEdit, EM_SETSEL, 0, -1);
    setStatus(L"Saving keeps the same UUID and login code.");
}

void Window::Impl::cancelEditor() {
    if (!addingPlayer && !editingPlayer) return;
    const bool cancelledAdd = addingPlayer;
    if (cancelledAdd && !draftPlayerId.empty()) store.remove(draftPlayerId);
    draftPlayerId.clear();
    refillList(std::min(selected,
                        static_cast<int>(store.players().size()) - 1));
    showScreen(Screen::Players);
    setStatus(cancelledAdd ? L"The new player was not saved."
                           : L"The player was not changed.");
}

void Window::Impl::removePlayer() {
    ic::Player *player = selectedPlayer();
    if (!player) return;
    const std::wstring name = wide(ic::identityOf(*player).name);
    if (kiki::native::notice::show(window,
                    (L"Remove " + name + L" from this machine?").c_str(),
                    L"Remove local player",
                    MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) != IDYES)
        return;
    const std::string id = player->text("id");
    if (!store.remove(id)) return;
    std::wstring error;
    const bool saved = persist(&error);
    refillList(std::min(selected,
                        static_cast<int>(store.players().size()) - 1));
    if (store.players().empty()) showScreen(Screen::Players);
    setStatus(saved ? L"Player removed." : error);
}

void Window::Impl::openPlayerFile() {
    const std::wstring file = path();
    if (file.empty() || !std::filesystem::is_regular_file(file)) {
        setStatus(L"The local player file does not exist yet.");
        return;
    }
    const HINSTANCE result = ShellExecuteW(
        window, L"open", file.c_str(), nullptr,
        std::filesystem::path(file).parent_path().c_str(), SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        setStatus(L"Windows could not open the local player file.");
        return;
    }
    setStatus(L"Opened the complete local player list. Close and reopen this window after making manual changes.");
}

void Window::Impl::openGameData() {
    const ic::Player *player = selectedPlayer();
    const ic::Identity identity = player ? ic::identityOf(*player)
                                         : ic::Identity{};
    if (!selectedGameStatePath || selectedGameStatePath->empty() ||
        identity.uuid.empty()) {
        setStatus(L"Select a player and a configured game first.");
        return;
    }
    const std::filesystem::path file =
        std::filesystem::path(*selectedGameStatePath) / L"local_ic" /
        L"player_data" / (wide(identity.uuid) + L".json");
    if (!std::filesystem::is_regular_file(file)) {
        setStatus(L"This player has no saved data for the selected game yet: " +
                  file.wstring());
        return;
    }
    const HINSTANCE result = ShellExecuteW(
        window, L"open", file.c_str(), nullptr, file.parent_path().c_str(),
        SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32) {
        setStatus(L"Windows could not open this player's saved game data.");
        return;
    }
    setStatus(L"Opened " + wide(identity.name) +
              L"'s saved data for the selected game.");
}

void Window::Impl::save() {
    std::wstring error;
    const bool savedEdit = editingPlayer;
    ic::Player original;
    if (savedEdit) {
        ic::Player *player = selectedPlayer();
        const std::wstring name = controlText(
            GetDlgItem(window, fieldEditId(0)));
        if (!player || name.find_first_not_of(L" \t") == std::wstring::npos) {
            setStatus(L"Give the player a name before saving.");
            return;
        }
        original = *player;
        if (!ic::setPlayerInitials(player, utf8(controlText(GetDlgItem(window, fieldEditId(3)))))) {
            setStatus(L"Use up to three letters or numbers for initials.");
            return;
        }
        ic::updateEditableProfile(player, utf8(name), selectedAvatar());
    } else {
        captureProfile();
        if (!captureName(&error)) {
            setStatus(error);
            return;
        }
    }
    if (!persist(&error)) {
        if (savedEdit && selectedPlayer())
            *selectedPlayer() = std::move(original);
        setStatus(error);
        return;
    }
    const std::wstring name = selectedPlayer()
        ? wide(ic::identityOf(*selectedPlayer()).name) : L"Player";
    draftPlayerId.clear();
    refillList(selected);
    showScreen(Screen::Players);
    if (savedEdit && selectedPlayer())
        setStatus(pushIdentityStatus(*selectedPlayer()));
    else
        setStatus(L"Saved " + name + L" locally. Select the player to make it active or log in.");
}

void Window::Impl::regenerateIdentity() {
    std::wstring error;
    if (addingPlayer) captureProfile();
    if (!captureName(&error)) {
        setStatus(error);
        return;
    }
    ic::Player *player = selectedPlayer();
    if (!player) {
        setStatus(L"Select a player first.");
        return;
    }
    if ((!player->text("user_uuid").empty() || !player->text("code").empty()) &&
        kiki::native::notice::show(
            window,
            L"Replace this player's UUID and login code?\n\n"
            L"The game will treat it as a different account. The replacement stays local and is never sent to Stern.",
            L"Regenerate identity", MB_ICONWARNING | MB_YESNO | MB_DEFBUTTON2) !=
            IDYES) {
        setStatus(L"The existing identity was kept.");
        return;
    }
    if (!assignIdentity(player, &error) ||
        (!addingPlayer && !persist(&error))) {
        setStatus(error);
        return;
    }
    loadFields();
    setStatus(addingPlayer
        ? L"A new local UUID and login code are ready. Choose Save Player to keep them."
        : L"New UUID and login code saved. " + pushIdentityStatus(*player));
}

std::wstring Window::Impl::usePlayer(bool login) {
    auto *player = selectedPlayer();
    if (!player) return L"Select a player first.";
    const auto identity = ic::identityOf(*player);
    if (login && (identity.uuid.empty() || identity.loginCode.empty()))
        return L"This profile has no login identity. Check your profiles in Toolkit > Insider Connected.";
    std::wstring error;
    if (!login) {
        const auto previous = store;
        if (!store.setActivePlayer(player->text("id")) || !persist(&error)) {
            store = previous;
            return error.empty() ? L"Could not save the default player." : error;
        }
        if (window) refillList(selected);
        return pushIdentityStatus(*player);
    }
    // Explicit scans must never replace another player's default shortcut.
    if (!session || !session->queueQrScan(identity.uuid, &error))
        return error.empty() ? L"The login scan was rejected." : error;
    return L"Login sent for " + wide(identity.name) + L". Check the player shown in the game.";
}

std::wstring Window::act(PlayerAction action, const std::string &uuid) {
    if (!impl_->paths) return L"Player management is unavailable.";
    // The tab and Toolkit share one editor. Never replace a pending edit with a stale selection.
    if (impl_->addingPlayer || impl_->editingPlayer || impl_->recoveryJob) {
        show();
        return L"Finish the open player change first.";
    }
    const bool editor = action == PlayerAction::Add || action == PlayerAction::Edit;
    if (editor) show();
    if (editor && !impl_->window) return L"The player editor could not open.";
    std::wstring error;
    if (!impl_->store.load(impl_->path(), &error))
        return error.empty() ? L"Could not read the player profiles." : error;
    if (action == PlayerAction::Add) {
        impl_->beginNewPlayer();
        return {};
    }
    const auto &players = impl_->store.players();
    const auto found = std::find_if(players.begin(), players.end(), [&](const auto &player) {
        return !uuid.empty() && ic::identityOf(player).uuid == uuid;
    });
    if (found == players.end()) {
        if (impl_->window) impl_->refillList(0);
        return L"This player is unavailable. Refresh and choose a player.";
    }
    impl_->selected = static_cast<int>(found - players.begin());
    if (editor) {
        impl_->refillList(impl_->selected);
        impl_->beginEditPlayer();
        return {};
    }
    const auto result = impl_->usePlayer(action == PlayerAction::Login);
    impl_->setStatus(result);
    return result;
}

}  // namespace kiki::native::ic_player_window
