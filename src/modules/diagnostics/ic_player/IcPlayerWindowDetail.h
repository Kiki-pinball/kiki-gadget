#pragma once

#include "IcPlayerWindow.h"
#include "modules/launchpad/artwork/InsiderArtworkDownload.h"
#include "IcPlayerIdentity.h"
#include "IcPlayerLayout.h"
#include "modules/workspace/shell/ThemedListBox.h"
#include "IcPlayerStore.h"
#include "PlayerRecovery.h"
#include "modules/workspace/shell/ToolWorkerPool.h"
#include "modules/workspace/shell/ProgressPopup.h"
#include "../../runtime/host/RuntimeHostDetail.h"
#include "../../runtime/sessions/advanced/AdvancedSession.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "modules/workspace/shell/ToolWindowPlacement.h"

#include <gdiplus.h>

#include <array>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace kiki::native::ic_player_window {

inline constexpr wchar_t kWindowClassName[] = L"KikiIcPlayerWindow";
inline constexpr wchar_t kPlacementScope[] = L"global";
inline constexpr wchar_t kPlacementKey[] = L"insider-connected-players";
inline constexpr tool_placement::Defaults kPlacementDefaults{
    920, 612, kMinimumWidth, kMinimumHeight, 10};

enum ControlId {
    IdPin = 6800,
    IdClose,
    IdEmpty,
    IdActivePlayerHint,
    IdIcOnline,
    IdRuntimeOverrideWarning,
    IdPlayers,
    IdNew,
    IdEdit,
    IdRemove,
    IdOpenPlayerFile,
    IdOpenGameData,
    IdSave,
    IdActivate,
    IdLogIn,
    IdMonitor,
    IdCancel,
    IdRegenerate,
    IdStatus,
    IdAvatarLabel,
    IdAvatar,
    IdColorLabel,
    IdColor,
    IdPreview,
    IdHotkeyLabel,
    IdHotkey,
    IdScannerLabel,
    IdScanner,
    IdIdentitySafetyNotice,
    IdRecover,
    IdDownloadAvatars,
    IdLoginHeading,
    IdFirstField = 6850,
};

inline constexpr std::array<int, 2> kHeaderControls{IdPin, IdClose};
// Keep profile actions together when the sign-in group wraps.
inline constexpr std::array<std::pair<int, int>, 4> kLeftLandingActions{{
    {IdNew, 118}, {IdEdit, 64}, {IdRemove, 95}, {IdRecover, 146}}};
inline constexpr std::array<std::pair<int, int>, 3> kRightLandingActions{{
    {IdMonitor, 148}, {IdActivate, 114}, {IdLogIn, 94}}};

/* The player record shows only what reaches the game: the name it displays
 * and the identity it authenticates. Other JSON keys survive untouched. */
struct Field {
    const wchar_t *label;
    const char *key;
    bool editable;
};

inline constexpr std::array<Field, 4> kFields{{
    {L"Display name", "display_name", true},
    {L"Player UUID", "user_uuid", false},
    {L"Login code", "code", false},
    {L"Initials (1–3)", "initials", true},
}};

inline int fieldLabelId(std::size_t index) {
    return IdFirstField + static_cast<int>(index) * 2;
}

inline int fieldEditId(std::size_t index) {
    return IdFirstField + static_cast<int>(index) * 2 + 1;
}

struct Window::Impl {
    struct RecoveryJob {
        ic::recovery::Scan scan;
        std::atomic<bool> done{false};
    };
    static constexpr UINT_PTR recoveryTimer = 6901;
    tool_workers::WorkerPool recoveryWorkers;
    tool_workers::CancelToken recoveryCancel;
    std::shared_ptr<RecoveryJob> recoveryJob;
    progress_popup::Window recoveryProgress;
    HINSTANCE instance = nullptr;
    HWND window = nullptr;
    const PortablePaths *paths = nullptr;
    workbench::Settings *settings = nullptr;
    LaunchSettings *launchSettings = nullptr;
    const std::wstring *selectedGameStatePath = nullptr;
    const std::wstring *selectedGameProfileId = nullptr;
    advanced_session::Session *session = nullptr;
    tool_chrome::ThemeBrushes brushes;
    HFONT fixedFont = nullptr;
    bool pinPreferenceExplicit = false;
    bool addingPlayer = false;
    bool editingPlayer = false;
    std::string draftPlayerId;
    std::function<void()> showNetworkMonitor;
    ic::PlayerStore store;
    int selected = -1;
    bool changingSelection = false;
    AvatarDownload downloadAvatars;
    insider_artwork::Inventory gallery;
    void refreshGallery();
    std::vector<detail::EmbeddedInsiderAvatar> avatars;
    ULONG_PTR gdiplusToken = 0;
    IStream *previewStream = nullptr;
    std::unique_ptr<Gdiplus::Image> previewImage;
    std::string previewAvatar;

    ~Impl();
    std::wstring path() const;
    std::wstring palette() const;
    bool pinByDefault() const;
    void applyTheme();
    HWND add(const wchar_t *className, const wchar_t *text, DWORD style,
             int id) const;
    void setStatus(const std::wstring &text) const;
    void createControls();
    void createFixedFont();
    void layout() const;
    void togglePinned();
    void savePlacement() const;
    void refillList(int select);
    enum class Screen { Players, NewPlayer, EditPlayer };
    void showScreen(Screen screen);
    void loadFields() const;
    ic::Player *selectedPlayer();
    bool captureName(std::wstring *error);
    bool assignIdentity(ic::Player *player, std::wstring *error);
    bool persist(std::wstring *error);
    std::wstring pushIdentityStatus(const ic::Player &player) const;
    void loadStore();
    void selectPlayer(int next);
    void beginNewPlayer();
    void beginEditPlayer();
    void cancelEditor();
    void removePlayer();
    void openPlayerFile();
    void openGameData();
    void beginRecovery();
    void finishRecovery();
    void cancelRecovery();
    void save();
    void regenerateIdentity();
    std::wstring usePlayer(bool login);
    void loadProfileFields();
    void captureProfile();
    std::string selectedAvatar() const;
    void avatarChanged();
    void chooseColor();
    void applyScannerPort();
    void loadRuntimeOptions() const;
    void saveRuntimeOption();
    void releasePreview();
    void drawPreview(const DRAWITEMSTRUCT *item);
    void drawPlayerRow(const DRAWITEMSTRUCT *item) const;
};

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam,
                                 LPARAM lParam);

}  // namespace kiki::native::ic_player_window
