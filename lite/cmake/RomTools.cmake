# Entered from the Windows source directory so Gadget's existing bundles
# retain their paths. Only dependencies of the four tools are built.
set(BUILD_TESTING OFF)
set(KIKI_CATALOG_DIR "" CACHE PATH "Optional local playfield metadata")
include(cmake/SourceBundles.cmake)
# DisplayShortcutDialogs.h owns the monitor policy and uses choice::show.
# Lite implements that UI contract in FLTK. Keep the other native dialogs
# used by the ROM tools, without linking a second choice renderer.
get_target_property(lite_dialog_sources kiki_windows_dialog SOURCES)
list(FILTER lite_dialog_sources EXCLUDE REGEX "/ChoiceDialog[^/]*[.]cpp$")
set_property(TARGET kiki_windows_dialog PROPERTY SOURCES "${lite_dialog_sources}")

# Only the reviewed export may enter a portable build. Public checkouts can
# use the identical export already present in Gadget without private access.
set(KIKI_ASSETS_DIR "" CACHE PATH "Optional Kiki assets checkout to verify the IC export")
include(cmake/InsiderResources.cmake)
if(KIKI_ASSETS_DIR)
  file(GLOB reviewed_catalogues CONFIGURE_DEPENDS "${KIKI_ASSETS_DIR}/catalogs/*.json")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${KIKI_ASSETS_DIR}/catalog.py" "${KIKI_ASSETS_DIR}/artwork.json" ${reviewed_catalogues})
  execute_process(COMMAND "${Python3_EXECUTABLE}" -B "${KIKI_ASSETS_DIR}/catalog.py"
    --check "${KIKI_IC_CATALOG}" COMMAND_ERROR_IS_FATAL ANY)
endif()
target_compile_definitions(kiki_runtime_host PRIVATE KIKI_LOCAL_ROM_ONLY)
include(cmake/PlayfieldResources.cmake)
include(cmake/PerformanceResources.cmake)

add_library(lite_rom_tools STATIC
  ../../platform/windows/ApplicationLaunch.cpp
  ../../modules/launchpad/achievements/AchievementLibrary.cpp
  ../../modules/launchpad/artwork/InsiderArtworkDownload.cpp
  ../../modules/launchpad/backglass/TransliteImage.cpp
  ../../modules/diagnostics/ic_player/ScannerPort.cpp
  ../../modules/diagnostics/ic_monitor/InsiderConnectedCapture.cpp
  ../../modules/diagnostics/ic_monitor/InsiderConnectedEvents.cpp
  ../../modules/diagnostics/ic_monitor/InsiderConnectedFeed.cpp
  ../../modules/diagnostics/ic_monitor/InsiderConnectedView.cpp
  ../../modules/diagnostics/ic_monitor/InsiderConnectedWindow.cpp
  ${KIKI_LAYOUT_EDITOR_SOURCES}
  ${KIKI_PERFORMANCE_MODEL} ${KIKI_PERFORMANCE_WINDOWS}
  ../../platform/windows/metrics/MetricsHttp.cpp
  ../../platform/windows/metrics/MetricsWorker.cpp
  ../../platform/windows/SessionLog.cpp
  ../../platform/windows/InputCapture.cpp
  ../../platform/windows/DisplayControl.cpp
  ../../modules/diagnostics/logs/LogLocations.cpp
  ../../modules/diagnostics/switch_history/SwitchHistoryWindow.cpp
  ../../modules/diagnostics/switch_history/SwitchRecording.cpp
  ../../modules/launchpad/controls/QuickSwitch.cpp
  ../../modules/workspace/presentation/BrowserDiagnosticsFrame.cpp
  ../../modules/workspace/presentation/RomFramePainting.cpp
  ../../modules/workspace/shell/ToolWindowPlacement.cpp
  ../../app/workspace/WorkspaceBrowserDiagnostics.cpp)
foreach(bundle IN ITEMS kiki_ic_player_store kiki_runtime_host kiki_checkpoint_name kiki_runtime_installation
    kiki_rom_launch kiki_root_inspection kiki_browser_view kiki_workspace_title kiki_remote_session
    kiki_advanced_session kiki_windows_dialog kiki_workbench kiki_tool_window_frame
    kiki_scenario_catalog kiki_playfield_layout kiki_firmware_playfield)
  target_sources(lite_rom_tools PRIVATE $<TARGET_OBJECTS:${bundle}>)
endforeach()
include_directories("${CMAKE_CURRENT_BINARY_DIR}")
target_compile_features(lite_rom_tools PRIVATE cxx_std_20)
target_compile_definitions(lite_rom_tools PRIVATE KIKI_EMBEDDED_PLAYFIELDS_ONLY)
target_link_libraries(lite_rom_tools PUBLIC kiki_prepare kiki_ui_rendering
  mfuuid comctl32 comdlg32 crypt32 dwmapi gdiplus ole32 oleaut32 shell32 shlwapi
  uuid uxtheme winmm ws2_32 pdh psapi dxgi)
add_library(lite_tool_resources OBJECT
  ${KIKI_ACHIEVEMENT_RESOURCES} ${KIKI_GADGET_INSIDER_AVATAR_RESOURCES}
  ${KIKI_PLAYFIELD_PROFILES} ${KIKI_PLAYFIELD_BUNDLE_RESOURCES}
  ${KIKI_LAYOUT_EDITOR_ASSET_RESOURCES} "${performance_resources}"
  ../../third_party/webview2/WebView2.rc)
target_include_directories(lite_tool_resources PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
target_sources(kiki-gadget-lite PRIVATE $<TARGET_OBJECTS:lite_tool_resources>)
