#include "KikiGadgetOperations.h"
#include "modules/game_library/manuals/ManufacturerManuals.h"
#include "modules/workspace/tooling/PlayfieldBundleResources.h"
#include "core/Json.h"
#include "core/SignedUpdateContract.h"
#include "platform/windows/CentralDataRoot.h"
#include "platform/windows/DesktopFileOpen.h"

#include "../modules/launchpad/notes/GameNotes.h"
#include "../modules/game_library/paths/NearbyFolder.h"
#include "../modules/game_library/stern/SternGameCode.h"
#include "../modules/game_library/stern/SternReleaseCatalog.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <system_error>

namespace kiki::gadget_app {
namespace {

namespace fs = std::filesystem;
using kiki::native::stern::ManualLink;

std::wstring comparablePath(std::wstring path) {
    std::transform(path.begin(), path.end(), path.begin(),
                   [](wchar_t character) { return std::towlower(character); });
    std::replace(path.begin(), path.end(), L'/', L'\\');
    while (!path.empty() && path.back() == L'\\') path.pop_back();
    return path;
}

// The inspected game root behind the selected card, when its extracted ROM
// is registered; the Stern identity (game id, edition) lives there.
const kiki::native::inspect::RootReport *selectedGameRoot(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    if (!table) return nullptr;
    const std::wstring romRoot = comparablePath(selectedRomRoot(state, *table));
    if (romRoot.empty()) return nullptr;
    for (const auto &root : state->gameRoots)
        if (comparablePath(root.path) == romRoot) return &root;
    return nullptr;
}

bool openInBrowser(AppState *state, const std::wstring &url,
                   const wchar_t *failureTitle) {
    const auto result = ShellExecuteW(state->window, L"open", url.c_str(),
                                      nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) > 32) return true;
    kiki::native::notice::show(
        state->window,
        (L"Windows could not open this address in your browser:\r\n\r\n" + url)
            .c_str(),
        failureTitle, MB_OK | MB_ICONERROR);
    return false;
}

// A downloaded manual opens in whatever the machine uses for PDFs.
void openLocalManual(AppState *state, const std::wstring &path) {
    const HRESULT result = kiki::native::desktop_file::open(path);
    if (SUCCEEDED(result)) return;
    wchar_t code[16]{};
    swprintf_s(code, L"0x%08lX", static_cast<unsigned long>(result));
    state->log.write(L"Manual desktop launch failed (" + std::wstring(code) + L"): " + path);
    kiki::native::notice::show(
        state->window,
        (L"Windows could not open this manual through the desktop (" + std::wstring(code) +
         L"). You can open the file directly in your PDF viewer:\r\n\r\n" + path)
            .c_str(),
        L"Cannot open the manual", MB_OK | MB_ICONERROR);
}

// Stern's own file name, so the local copy matches the mirror and the site.
std::wstring manualFileName(const ManualLink &manual) {
    const std::size_t slash = manual.url.find_last_of(L'/');
    return slash == std::wstring::npos ? manual.url
                                       : manual.url.substr(slash + 1);
}

bool localManualComplete(const std::wstring &path, const ManualLink &manual) {
    std::error_code ignored;
    const auto size = fs::file_size(fs::path(path), ignored);
    std::string digest;
    return !ignored && manual.bytes > 0 && size == manual.bytes &&
           native::update::sha256File(path, &digest) && digest == manual.sha256Hex;
}

}  // namespace

const kiki::native::game_notes::Note *applicableGameNote(
    const AppState *state, std::wstring_view gameIdOrProfileId) {
    const auto *note = kiki::native::game_notes::noteFor(gameIdOrProfileId);
    if (!note || !state) return note;
    if (note->hideWithAchievementArtwork &&
        state->artworkInstalled.achievements)
        return nullptr;
    return note;
}

namespace {

bool equalsIgnoringCase(std::wstring_view left, std::wstring_view right) {
    return left.size() == right.size() &&
           std::equal(left.begin(), left.end(), right.begin(),
                      [](wchar_t a, wchar_t b) {
                          return std::towlower(a) == std::towlower(b);
                      });
}

// "foo_fighters_le" from "FOO_FIGHTERS_LE/1.04.0" (or a bare game id).
std::wstring gameIdFromProfile(std::wstring_view profileOrGameId) {
    std::wstring id(profileOrGameId.substr(0, profileOrGameId.find(L'/')));
    return lowercase(std::move(id));
}

// The edition a game id names by its suffix, so a Pro profile picks the Pro
// catalog row when Premium and LE share the same download.
std::wstring_view editionFromGameId(std::wstring_view gameId) {
    const auto endsWith = [&](std::wstring_view suffix) {
        return gameId.size() >= suffix.size() &&
               gameId.substr(gameId.size() - suffix.size()) == suffix;
    };
    if (endsWith(L"_le")) return L"LE";
    if (endsWith(L"_pro")) return L"Pro";
    if (endsWith(L"_pre") || endsWith(L"_premium")) return L"Pre";
    return {};
}

const kiki::native::stern::Release *releaseFor(std::wstring_view title,
                                               std::wstring_view edition) {
    const kiki::native::stern::Release *titleOnly = nullptr;
    for (const auto &release : kiki::native::stern::releaseCatalog()) {
        if (!equalsIgnoringCase(release.title, title)) continue;
        if (equalsIgnoringCase(release.edition, edition)) return &release;
        if (!titleOnly) titleOnly = &release;
    }
    return edition.empty() ? titleOnly : nullptr;
}

bool identityFromCatalog(SelectedGameIdentity *identity) {
    const auto images = kiki::native::stern::sdImagesForGame(identity->gameId);
    if (images.empty()) return false;
    const std::wstring_view wanted = editionFromGameId(identity->gameId);
    const kiki::native::stern::SdImage *chosen = images.front();
    for (const auto *image : images)
        if (!wanted.empty() && image->edition == wanted) chosen = image;
    identity->title = chosen->title;
    identity->edition = chosen->edition;
    return true;
}

bool identityFromRelease(SelectedGameIdentity *identity,
                         std::wstring_view detectedName) {
    const auto match = kiki::native::stern::matchRelease(detectedName);
    if (!match.exact || !match.release) return false;
    identity->title = match.release->title;
    identity->edition = match.release->edition;
    identity->year = match.release->year;
    return true;
}

}  // namespace

SelectedGameIdentity selectedGameIdentity(AppState *state, bool cachedOnly) {
    SelectedGameIdentity identity;
    if (!state) return identity;
    const auto *table = selectedSimpleTable(state);
    std::wstring profile = state->selectedGameProfileId;
    if (profile.empty() && table)
        profile = cachedOnly ? table->profileId : selectedTableProfileId(state, *table);
    if (profile.empty())
        if (const auto *root = selectedGameRoot(state))
            profile = kiki::native::wide(root->identity.gameId);
    identity.gameId = gameIdFromProfile(profile);
    if (!identity.gameId.empty() && !identityFromCatalog(&identity))
        identityFromRelease(&identity, identity.gameId);
    if (!identity.known() && table) identityFromRelease(&identity, table->title);
    if (identity.known() && !identity.year)
        if (const auto *release = releaseFor(identity.title, identity.edition))
            identity.year = release->year;
    return identity;
}

const kiki::native::stern::Release *selectedGameRelease(AppState *state) {
    const SelectedGameIdentity identity = selectedGameIdentity(state);
    return identity.known() ? releaseFor(identity.title, identity.edition)
                            : nullptr;
}

const ManualLink *selectedGameManual(AppState *state) {
    const SelectedGameIdentity identity = selectedGameIdentity(state);
    // Prefer the exact diagram edition over a title-only catalog fallback.
    auto model = native::utf8(identity.gameId);
    for (char &c : model) if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    std::string source;
    native::json::Value doc;
    if (native::playfield_bundles::embeddedProvider().read(model, "source.json", &source) &&
        native::json::parse(source, &doc) && doc.find("drawings")) {
        const auto *hash = doc.find("manual_sha256");
        if (hash && hash->isString())
            for (const auto &manual : native::stern::manualCatalog())
                if (manual.sha256Hex == hash->string()) return &manual;
    }
    return kiki::native::manuals::findForGame(identity.gameId, identity.title,
                                            identity.edition);
}

void openSelectedGameFolder(AppState *state) {
    if (!state) return;
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    const std::wstring romRoot = selectedRomRoot(state, *table);
    const std::wstring folder = kiki::native::nearby::folder(
        {table->directory, selectedTableFile(state, *table),
         kiki::native::nearby::tableRootAboveRomRoot(romRoot), romRoot});
    if (folder.empty()) {
        kiki::native::notice::show(
            state->window,
            (L"None of this game's folders exist right now:\r\n\r\n" +
             table->directory +
             L"\r\n\r\nIf the game moved, remove it from the library and add its new location.")
                .c_str(),
            L"Game folder not found", MB_OK | MB_ICONWARNING);
        return;
    }
    const auto result = ShellExecuteW(state->window, L"open", folder.c_str(),
                                      nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32)
        kiki::native::notice::show(
            state->window,
            (L"Windows could not open the game folder:\r\n\r\n" + folder).c_str(),
            L"Cannot open game folder", MB_OK | MB_ICONERROR);
}

void openSelectedGameManual(AppState *state) {
    if (!state) return;
    const auto *manual = selectedGameManual(state);
    if (!manual) {
        kiki::native::notice::show(
            state->window,
            L"No service manual link is recorded for this game. Kiki records "
            L"the links it knew when this Gadget was released. Check the manufacturer's support page.",
            L"Manual not recorded", MB_OK | MB_ICONINFORMATION);
        return;
    }
    for (const auto &root : {state->paths.dataRoot, native::centralDataRoot()}) {
        if (root.empty()) continue;
        const auto local = (fs::path(root) / "manuals" / manualFileName(*manual)).wstring();
        if (localManualComplete(local, *manual)) {
            openLocalManual(state, local);
            return;
        }
    }
    openInBrowser(state, manual->url, L"Cannot open the manual");
}

}  // namespace kiki::gadget_app
