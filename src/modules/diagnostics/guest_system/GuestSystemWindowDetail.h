#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "GuestSystemWindow.h"
#include "modules/diagnostics/memory/GuestMemoryEdit.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "modules/workspace/shell/ToolWindowPlacement.h"

#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace kiki::native::guest_system {

inline constexpr wchar_t kClassName[] = L"KikiGuestSystemWindow";
inline constexpr UINT_PTR kRefreshTimer = 1;
inline constexpr UINT kRefreshMilliseconds = 500;
inline constexpr wchar_t kPlacementScope[] = L"global";
inline constexpr wchar_t kPlacementKey[] = L"Guest System";
inline constexpr tool_placement::Defaults kPlacementDefaults{
    1120, 820, 800, 600, 9};

enum ControlId {
    IdPin = 6100,
    IdClose,
    IdRefresh,
    IdProcesses,
    IdRegions,
    IdAddress,
    IdLength,
    IdRead,
    IdBytes,
    IdAllowProtected,
    IdApply,
    IdUndo,
    IdStatus,
    IdThreadHeading,
    IdRegionHeading,
};

inline constexpr std::array<int, 2> kHeaderControls{IdPin, IdClose};

int scaled(HWND window, int value);
std::wstring hexadecimal(std::uint64_t value, int width = 0);
std::wstring controlText(HWND control);
bool parseUnsigned(const std::wstring &text, std::uint64_t *value);

struct Window::Impl {
    HINSTANCE instance = nullptr;
    HWND window = nullptr;
    advanced_session::Session *session = nullptr;
    const PortablePaths *paths = nullptr;
    workbench::Settings *settings = nullptr;
    bool pinPreferenceExplicit = false;
    bool remoteMemoryWritesEnabled = false;
    bool updatingLists = false;
    tool_chrome::ThemeBrushes brushes;
    HFONT fixedFont = nullptr;
    advanced_session::Mode observedMode = advanced_session::Mode::None;
    std::uint64_t observedSessionId = 0;
    ULONGLONG nextLocalPoll = 0;
    std::uint64_t topologyGeneration = 0;
    std::uint64_t readAddress = 0;
    std::vector<std::uint8_t> readBytes;
    std::vector<RuntimeGuestThread> threads;
    std::vector<RuntimeGuestMemoryRegion> regions;
    guest_memory::EditJournal undoJournal;

    ~Impl();
    std::wstring palette() const;
    void applyTheme();
    void togglePinned();
    void setStatus(const std::wstring &text) const;
    void clearSessionState();
    void populateThreads(std::vector<RuntimeGuestThread> next);
    void populateRegions(std::vector<RuntimeGuestMemoryRegion> next,
                         std::uint64_t generation);
    void refreshData(bool forceRegions = false);
    void selectRegion(int index);
    void readSelection();
    void applyEdit();
    void undoLastEdit();
    HWND add(const wchar_t *className, const wchar_t *text,
             DWORD style, int id) const;
    void createControls();
    void createFixedFont();
    void layout() const;
    void savePlacement() const;
};

LRESULT CALLBACK procedure(HWND window, UINT message,
                           WPARAM wParam, LPARAM lParam);

}  // namespace kiki::native::guest_system
