#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "platform/windows/style/Palette.h"
#include "modules/diagnostics/ic_player/PlayerAction.h"
#include "modules/launchpad/controls/InputBinding.h"

#include <array>
#include <map>
#include <memory>
#include <atomic>
#include <string>
#include <vector>
#include <functional>

namespace kiki::native::achievements {

struct PlayerChoice {
    std::string uuid;
    std::wstring name;
    std::string id, initials, avatar;
};
struct GameProgressSource { std::wstring profile, statePath; };
// Include the other commands so a player shortcut can warn about conflicts.
using PlayerKeys = std::array<bindings::Assignment, bindings::kActionCount>;
struct ViewerContext {
    std::vector<PlayerChoice> players;
    std::vector<GameProgressSource> games;
    std::map<std::wstring, std::wstring> artwork;
    std::string activePlayer;
    std::wstring historyRoot;
    std::string selectedPlayer;
    std::function<void(const std::string &)> selectPlayer;
};

// Construct work on the UI thread; execute it using only captured values.
using ContextWork = std::function<ViewerContext(const std::atomic<bool> &)>;
using ContextRequest = std::function<ContextWork()>;

using Palette = kiki::native::tool_theme::EmbeddedPalette;

class View {
public:
    struct Impl;
    View();
    ~View();
    View(const View &) = delete;
    View &operator=(const View &) = delete;

    bool initialize(HINSTANCE instance, HWND parent,
                    const std::wstring &libraryRoot,
                    const std::wstring *selectedState,
                    const std::wstring *selectedProfile,
                    std::wstring *error = nullptr, const std::wstring &dataRoot = {});
    void show(bool visible);
    using PlayerAction = std::function<std::wstring(ic_player_window::PlayerAction, const std::string &)>;
    void setPlayerAction(PlayerAction action);
    using ReadKeys = std::function<PlayerKeys()>;
    using SaveKey = std::function<std::wstring(size_t, const bindings::Assignment &)>;
    void setPlayerKeys(ReadKeys read, SaveKey save);
    bool editingText() const;
    void invitePlayers();
    using CabinetPath = std::function<std::wstring()>;
    using CabinetLogin = std::function<std::wstring(const std::string&)>;
    void setCabinetHost(CabinetPath path, CabinetLogin login, CabinetPath vpxSettings);
    void refreshPlayers();
    void badgeStatus(const std::string &family, const std::wstring &message, bool running);
    void layout(int x, int y, int width, int height);
    void setPalette(const Palette &palette, COLORREF shellTop);
    HWND window() const;
    bool confirmClose();
    void setContextProvider(std::function<ViewerContext()> provider);
    void setContextLoader(ContextRequest request);
    // A deliberate click supplies the displayed family, independent of the Games tab.
    using ArtworkAction = std::function<void(const std::string &, const std::wstring &)>;
    void setArtworkAction(ArtworkAction action);
    void refreshArtwork();
    void refresh();
    bool refreshing() const;
    /* Re-points the catalogue at the game selected on the Games page
     * when that game has one; a game without a catalogue keeps the
     * current choice and says so in the header. */
    void followSelectedGame();

private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace kiki::native::achievements
