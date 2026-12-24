#pragma once

#include "WorkspaceWindowsDetail.h"
#include "modules/workspace/presentation/ManualReference.h"
#include "modules/workspace/tooling/PlayfieldBundleStore.h"
#include "platform/windows/dialogs/Notice.h"

#include <memory>

namespace kiki::native::workspace {

int scaled(HWND window, int value);
const wchar_t *windowKey(Kind kind);
workspace_title::Role windowRole(Kind kind);
const wchar_t *windowTitle(Kind kind);
bool usesPlayfieldView(Kind kind);
bool usesNativeFrame(Kind kind);
bool gameHasTopper(const Windows::Impl *owner);
void updatePaletteGame(Context *context);
void toggleTool(Windows::Impl *owner, ToolWindow window);
// Restores a minimized window and brings it to the front; a Toolkit press on
// an open window that is behind others.
void bringToFront(HWND window);

void releaseRomBackbuffer(Context *context);
ToolTheme toolTheme(const Context *context);
DialogTheme dialogTheme(const Context *context);
COLORREF mixColor(COLORREF first, COLORREF second, int firstWeight);
void refreshThemeBrushes(Context *context);
bool setTextIfChanged(HWND control, const wchar_t *text);
std::wstring sessionClockText(const Windows::Impl *owner);
void setEnabledIfChanged(HWND control, bool enabled);
HWND addChild(Context *context, const wchar_t *kind, const wchar_t *text,
              DWORD style, int id);
HWND addControlTooltip(HWND owner, HWND target, const wchar_t *text);
HWND addFpsOverlayTooltip(Context *context);
void roundChildWindow(HWND child, int logicalRadius);
int toolHeaderHeight(HWND window);
void applyToolChrome(Context *context);

std::wstring markerKey(const remote::DeviceState &state);
std::vector<remote::DeviceState> liveLamps(Context *context);
std::vector<remote::DeviceState> liveTopperLamps(Context *context);
std::vector<remote::DeviceState> liveTopperServos(
    Context *context, const remote::Snapshot &fallback);
remote::Snapshot liveDeviceSnapshot(Context *context,
                                    const remote::Snapshot &fallback);
std::wstring deviceStateText(const remote::DeviceState &state);
std::vector<remote::DeviceState> visibleDevices(
    Context *context, const remote::Snapshot &snapshot);
// Which Stern manual table a reported device belongs to, and the bus it was
// reported on; see modules/workspace/presentation/ManualReference.h.
manual_reference::Family deviceFamily(const remote::DeviceState &state);
manual_reference::Table manualTable(const remote::DeviceState &state);
// Orders rows by one Device Inventory column (0 ID, 1 ADDRESS, 2 SLOT,
// 3 INDEX, 4 TYPE, 5 STATE, 6 NAME); a negative column keeps the manual's
// table-then-ID order.
void sortDeviceRows(std::vector<remote::DeviceState> *rows, int column,
                    bool ascending);
void toggleDeviceSort(Context *context, int column);
void populateDeviceList(Context *context, const remote::Snapshot &snapshot);
void resetDeviceActivity(Context *context, const remote::Snapshot &snapshot);
bool motorish(const remote::DeviceState &state);
std::wstring upper(std::wstring value);
bool motorDrive(const remote::DeviceState &state);
std::vector<remote::DeviceState> liveMechanisms(
    Context *context, const remote::Snapshot &snapshot);
std::map<std::wstring, playfield::Point> *mechanismPositions(
    Context *context, const remote::DeviceState &state);
void refreshChartControlState(Context *context);
void updateCharts(Context *context, const remote::Snapshot &snapshot);

RECT playfieldCanvas(Context *context);
void loadPlayfield(Context *context);
/* The playfield bundles as this Gadget sees them, in the layout editor's
 * order: the developer checkout when one is configured, else the embedded
 * bundles under the viewer's own saved edits. The views read layouts and
 * artwork through the same provider so an edit shows up everywhere. */
std::unique_ptr<playfield_bundles::Provider> layoutProviderForViews(Context *context);
std::unique_ptr<playfield_bundles::Provider> bundleProviderForViews(
    Context *context);
// Hosts the playfield layout editor from inside the Gadget over a loopback
// server and opens it for the selected game; see
// modules/workspace/tooling/LayoutEditorServer.h. stopLayoutEditor shuts the
// server down at teardown. Without a view, toggleLayoutEditor is the Toolkit's
// Playfield Tools button: its first window opens on Light Tools and later
// presses hide or show only the windows that button created (see
// modules/workspace/presentation/PlayfieldToolsGroup.h).
void openLayoutEditor(Context *context, const std::wstring &view = L"");
void toggleLayoutEditor(Context *context, const std::wstring &view = L"");
void stopLayoutEditor();
void refreshLayoutLibrary(Windows::Impl *owner);
void refreshLayoutViews(Windows::Impl *owner);
bool layoutViewsActive();
bool browserSwitchesActive();
void releaseBrowserSwitches(Windows::Impl *owner, bool abandon = false);
void handleBrowserSwitchBinding(Windows::Impl *owner, const std::wstring &binding);
void updatePlaytestDetails(Context *context);
std::wstring childText(HWND parent, int id);
void refreshCheckpointControls(Context *context);
void saveCheckpoint(Context *context);
void restoreCheckpoint(Context *context);
void dropCheckpoint(Context *context);
void populatePlaytestActions(Context *context);
bool selectIdlePlaytestGame(Context *context);
std::wstring playtestProfile(Context *context);
void reloadPlaytests(Context *context);
void releasePlaytestSwitches(Context *context);
void stopPlaytest(Context *context, const std::wstring &status);
void beginPlaytest(Context *context, bool restart);
void acknowledgePlaytestSession(Context *context);
void servicePlaytest(Context *context);
void layout(Context *context);
void togglePaletteMode(Context *context);
bool updatePaletteSession(Context *context);
void createPaletteControls(Context *context);
void createSwitchControls(Context *context);
void createLightControls(Context *context);
void createTopperControls(Context *context);
void createExpressionControls(Context *context);
void refreshTopperRuntimeControls(Context *context);
void createMechanismControls(Context *context);
void createDeviceControls(Context *context);
void createChartControls(Context *context);
void createPlaytestControls(Context *context);
void createWorkspaceControls(Context *context);
bool handlePaletteCommand(Context *context, int id, WPARAM wParam);
bool handleToolCommand(Context *context, int id, WPARAM wParam);
bool handlePlaytestCommand(Context *context, int id, WPARAM wParam);
void handleSwitchCommand(Context *context, int id);
bool handleWorkspacePointerDown(Context *context, LPARAM lParam);
void paintWorkspaceWindow(Context *context);
bool handleWorkspaceNotify(Context *context, LPARAM lParam, LRESULT *result);
LRESULT workspaceHitTest(Context *context, WPARAM wParam, LPARAM lParam);

bool sameSwitchRows(const std::vector<RuntimeSwitchState> &left,
                    const std::vector<RuntimeSwitchState> &right);
bool sameSwitchIdentity(const std::vector<RuntimeSwitchState> &left,
                        const std::vector<RuntimeSwitchState> &right);
bool sameDeviceRows(const std::vector<remote::DeviceState> &left,
                    const std::vector<remote::DeviceState> &right);
void setSwitchStatus(Context *context, const std::wstring &status);
void setSwitchView(Context *context, bool layoutView, bool persist);
void populateSwitchMatrix(Context *context,
                          const std::vector<RuntimeSwitchState> &states);
void refreshSwitchMatrix(Context *context);

enum class FramePaint { Failed, Placeholder, Ready };
FramePaint paintRom(Context *context, HDC device, const RECT &client,
                    const std::shared_ptr<const DisplaySnapshot> &frame);
FramePaint paintSecondDisplay(Context *context, HDC device, const RECT &client,
                              const std::shared_ptr<const DisplaySnapshot> &frame);
unsigned secondDisplayRotation(Context *context);
void showSecondDisplayRotationMenu(Context *context, POINT position);
void paintSimplePlayfieldOverlay(Context *context, HDC device,
                                 const RECT &client);
void paintToolChrome(Context *context, HDC device, const RECT &client);
void paintSwitchToolWell(Context *context, HDC device, const RECT &client);
void paintLights(Context *context, HDC device, const RECT &client,
                 const remote::Snapshot &remoteState);
void paintCharts(Context *context, HDC device, const RECT &client);
void paintRemoteSummary(Context *context, HDC device, const RECT &client,
                        const remote::Snapshot &remoteState);
void paintTool(Context *context, HDC device, const RECT &client);
void drawWorkspaceButton(const DRAWITEMSTRUCT *item);
bool switchAction(Context *context, const wchar_t *id, bool closed,
                  bool reportFailure = true);
void tapSwitch(Context *context, const wchar_t *id);
void tapQuickSwitch(Context *context, quick_switch::Action action);
bool localRomActive(const Context *context);
void setRomControls(Context *context, bool show);
void layoutRomControls(Context *context, const RECT &client);
void pressRomControl(Context *context, int id);
void releaseRomControl(Context *context, int id);
int fixedSwitchSlot(const std::wstring &manualId);
bool useFixedSwitchLayout(const Context *context);
SwitchGridMetrics switchGridMetrics(HWND window, const Context *context);
RECT switchCellRect(HWND window, const Context *context, size_t index);
int switchAtPoint(HWND window, const Context *context, POINT point);
std::wstring switchDetail(const RuntimeSwitchState &state);
void paintSwitchGrid(HWND window, Context *context, HDC device);
LRESULT CALLBACK switchGridProcedure(HWND window, UINT message,
                                     WPARAM wParam, LPARAM lParam);
void releaseRequestedSwitches(Context *context);
LRESULT CALLBACK procedure(HWND window, UINT message,
                           WPARAM wParam, LPARAM lParam);

}  // namespace kiki::native::workspace
