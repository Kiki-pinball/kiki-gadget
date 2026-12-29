include("${CMAKE_CURRENT_LIST_DIR}/SourceBundles.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/Lzma.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/BuildIdentity.cmake")

include("${KIKI_GADGET_SOURCE_DIR}/cmake/PipelineBuild.cmake")

if(NOT KIKI_HOST_BUILD_DIR)
  set(legacy_package_sources
    ../../modules/runtime/packages/GameAccessRepair.cpp
    ../../modules/runtime/packages/NativeComponentInstall.cpp
    ../../modules/runtime/packages/NativeLaunchComponents.cpp
    ../../modules/runtime/packages/NativeBackendUpdate.cpp
    ../../modules/runtime/packages/SystemDelivery.cpp
    ../../modules/runtime/packages/SystemPackages.cpp
    ../../modules/runtime/packages/SystemTableSetup.cpp
    ../../modules/runtime/packages/SystemPackagesCommand.cpp
    ../../modules/runtime/packages/SystemPackagesWindow.cpp)
endif()

# Attach the shared Full sources, resources and libraries to an executable
# whose entry point and edition the caller supplies.
function(kiki_gadget_full target)
target_sources(${target} PRIVATE
  ../../modules/vpx/setup/VisualPinballBuild.cpp
  ../../modules/updates/sources/PipelineBuild.cpp
  ../../modules/updates/sources/PublicGadgetRelease.cpp
  ../../modules/updates/sources/EditionPackage.cpp
  ../../app/EditionUpdateCommand.cpp
  ../../modules/updates/sources/RuntimeUpdates.cpp
  ../../modules/updates/sources/PipelineUpdate.cpp
  ../../modules/updates/sources/PairedUpdate.cpp
  ../../modules/launchpad/scores/ScoreHistory.cpp
  ../../modules/launchpad/scores/ScoreModel.cpp
  ${legacy_package_sources}
  ${KIKI_LZMA_RESOURCES}
  ${KIKI_TOOL_RESOURCES}
  ${KIKI_TABLE_SCRIPT_IDENTITY_OBJECTS}
  ../../modules/vpx/table_script/TableScript.cpp
  ../../modules/vpx/authoring/TableAuthoring.cpp
  ../../modules/vpx/authoring/TableGuidanceWindow.cpp
  ../../modules/vpx/authoring/TableGuidanceDocument.cpp
  ../../modules/vpx/authoring/TableGuidanceCatalog.cpp
  ../../modules/vpx/authoring/TableGuidanceStorage.cpp
  ../../modules/vpx/authoring/TableGuidanceLibrary.cpp
  ../../modules/vpx/authoring/TableGuidanceSync.cpp
  ../../app/TableGuidanceCommands.cpp
  ../../modules/vpx/table_script/PinMameRoms.cpp
  ${KIKI_CUSTOM_ARTWORK_OBJECTS}
  ../../modules/launchpad/artwork/InsiderArtworkDownload.cpp
  ${KIKI_NODE_LCD_BANK_OBJECTS}
  ../../platform/windows/DataManagement.cpp
  ../../platform/windows/SingleInstance.cpp
  ../../platform/windows/ApplicationLaunch.cpp
  ../../platform/windows/DesktopFileOpen.cpp
  ../../platform/windows/DisplayControl.cpp
  ${KIKI_JSON_OBJECTS}
  ${KIKI_SIGNED_UPDATE_OBJECTS}
  ${KIKI_PREPARED_UPDATE_INSTALLER_OBJECTS}
  ${KIKI_APPLICATION_SHELL_SOURCES}
  ${KIKI_VPX_APPLICATION_SOURCES}
  ${KIKI_ABOUT_VIEW_OBJECTS}
  ../../modules/launchpad/about/AboutDialog.cpp
  ${KIKI_CONTRIBUTOR_CATALOG_OBJECTS}
  ../../modules/launchpad/notes/GameNotes.cpp
  ${KIKI_ADVANCED_SESSION_OBJECTS}
  ${KIKI_ACHIEVEMENTS_VIEW_OBJECTS}
  ../../modules/launchpad/achievements/dashboard/Dashboard.rc
  ${KIKI_ACHIEVEMENT_RESOURCES}
  ${KIKI_WINDOWS_DIALOG_OBJECTS}
  ${KIKI_COMMAND_LINE_OBJECTS}
  ${KIKI_RUNTIME_FAILURE_GUIDANCE_OBJECTS}
  ${KIKI_RUNTIME_SELECTION_OBJECTS}
  ${KIKI_DOWNLOAD_OBJECTS}
  ${KIKI_STERN_GAME_CODE_OBJECTS}
  ${KIKI_GAME_DOWNLOAD_OBJECTS}
  ${KIKI_DOWNLOAD_SOURCE_OBJECTS}
  ${KIKI_NEARBY_FOLDER_OBJECTS}
  ${KIKI_DRIVE_ARTIFACT_CATALOG_OBJECTS}
  ${KIKI_CRYPTO_OBJECTS}
  ../../modules/launchpad/dashboard/ArtworkCache.cpp
  ${KIKI_GAME_PRESENTATION_OBJECTS}
  ${KIKI_EXT_OBJECTS}
  ${KIKI_RAW_EXTRACTION_OBJECTS}
  ${KIKI_LOG_DIAGNOSTIC_OBJECTS}
  ${KIKI_FAT_OBJECTS}
  ${KIKI_FORMAT_OBJECTS}
  ${KIKI_FRONTEND_MAINTENANCE_OBJECTS}
  ${KIKI_GOOGLE_ACCOUNT_OBJECTS}
  ${KIKI_BACKGLASS_OBJECTS}
  ${KIKI_BACKGLASS_WINDOW_SOURCES}
  $<TARGET_OBJECTS:kiki_video_conversion>
  ${KIKI_DRIVE_TABLES_OBJECTS}
  ${KIKI_DRIVE_TABLES_WINDOW_SOURCES}
  ${KIKI_GAME_DOWNLOAD_WINDOW_SOURCES}
  ${KIKI_GADGET_UPDATE_SOURCE_OBJECTS}
  ${KIKI_GUEST_MEMORY_EDIT_OBJECTS}
  ../../modules/diagnostics/guest_system/GuestSystemWindow.cpp
  ../../modules/diagnostics/guest_system/GuestSystemData.cpp
  ../../modules/diagnostics/guest_system/GuestSystemMemory.cpp
  ../../modules/diagnostics/guest_system/GuestSystemView.cpp
  ../../modules/launchpad/dashboard/CardGridLayout.cpp
  ${KIKI_GAME_READINESS_OBJECTS}
  ${KIKI_GAME_DISCOVERY_OBJECTS}
  ${KIKI_IMAGE_OBJECTS}
  ${KIKI_IMAGE_INPUT_OBJECTS}
  ${KIKI_IMAGE_TOOLS_OBJECTS}
  ${KIKI_IC_PLAYER_STORE_OBJECTS}
  ../../modules/diagnostics/ic_player/IcPlayerEditor.cpp
  ../../modules/diagnostics/ic_player/IcPlayerRecovery.cpp
  ../../modules/diagnostics/ic_player/ScannerPort.cpp
  ../../modules/diagnostics/ic_player/IcPlayerView.cpp
  ../../modules/diagnostics/ic_player/IcPlayerWindow.cpp
  ../../modules/diagnostics/ic_monitor/InsiderConnectedCapture.cpp
  ../../modules/diagnostics/ic_monitor/InsiderConnectedEvents.cpp
  ../../modules/diagnostics/ic_monitor/InsiderConnectedFeed.cpp
  ../../modules/diagnostics/ic_monitor/InsiderConnectedView.cpp
  ../../modules/diagnostics/ic_monitor/InsiderConnectedWindow.cpp
  ${KIKI_IMPORT_PLAN_OBJECTS}
  ${KIKI_CARD_PROVIDER_OBJECTS}
  ${KIKI_LED_REPLAY_OBJECTS}
  ${KIKI_LED_REPLAY_WINDOW_SOURCES}
  ../../modules/workspace/presentation/LightView.cpp
  ${KIKI_LIBRARY_ONBOARDING_OBJECTS}
  ${KIKI_MANAGED_VPX_SESSION_OBJECTS}
  ${KIKI_PACKAGE_OBJECTS}
  ../../modules/launchpad/notifications/NotificationToasts.cpp
  ${KIKI_PLAYFIELD_LAYOUT_OBJECTS}
  ${KIKI_FIRMWARE_PLAYFIELD_OBJECTS}
  ${KIKI_SCENARIO_CATALOG_OBJECTS}
  ${KIKI_SCENARIO_RUNNER_OBJECTS}
  ../../modules/launchpad/controls/QuickSwitch.cpp
  ${KIKI_RELINK_OBJECTS}
  ${KIKI_RELEASE_DESCRIPTION_OBJECTS}
  ${KIKI_REMOTE_SESSION_OBJECTS}
  ${KIKI_ROOT_INSPECTION_OBJECTS}
  ../../modules/launchpad/dashboard/ExtractedGameArtwork.cpp
  ../../modules/launchpad/dashboard/InferredArtworkCache.cpp
  ${KIKI_ROM_ASSOCIATION_OBJECTS}
  ${KIKI_SESSION_STATUS_OBJECTS}
  ${KIKI_SETUP_LOCATION_OBJECTS}
  ${KIKI_STERN_RELEASE_OBJECTS}
  ../../modules/configuration/stern_setup/SternSetupWindow.cpp
  ../../modules/configuration/stern_setup/SternSetupSelection.cpp
  ../../modules/configuration/stern_setup/SternSetupControls.cpp
  ../../modules/configuration/stern_setup/SternSetupRendering.cpp
  ${KIKI_UPDATE_JOURNAL_OBJECTS}
  ${KIKI_UPDATE_POLICY_SOURCES}
  ${KIKI_UPDATE_PROGRESS_OBJECTS}
  ${KIKI_VPX_SETUP_OBJECTS}
  ${KIKI_VPX_PACKAGE_SOURCE_SOURCES}
  ../../modules/diagnostics/live_log/LiveLogView.cpp
  ../../modules/diagnostics/live_log/LiveLogWindow.cpp
  ${KIKI_VISUAL_PINBALL_UPDATE_OBJECTS}
  ${KIKI_WORKBENCH_OBJECTS}
  ${KIKI_TOOL_WINDOW_SHELL_SOURCES}
  ${KIKI_WORKSPACE_WINDOW_SOURCES}
  ${KIKI_WORKSPACE_TITLE_OBJECTS}
  ${KIKI_LAYOUT_EDITOR_SOURCES}
  ${KIKI_ROM_BUNDLE_OBJECTS}
  ${KIKI_ROM_SET_OBJECTS}
  ${KIKI_ROM_SET_INSTALL_OBJECTS}
  ${KIKI_ZIP_OBJECTS}
  ${KIKI_RUNTIME_HOST_OBJECTS}
  ${KIKI_PLAYFIELD_PROFILES}
  ${KIKI_PLAYFIELD_BUNDLE_RESOURCES}
  ${KIKI_LAYOUT_EDITOR_ASSET_RESOURCES}
  "${CMAKE_CURRENT_BINARY_DIR}/ReleaseDescriptions.rc"
  ${KIKI_SCENARIO_RESOURCES}
  ${KIKI_GADGET_INSIDER_AVATAR_RESOURCES}
  "${KIKI_GADGET_SOURCE_DIR}/resources/kiki.rc")
# Recompile the native resources when only the artwork changes.
set(ic_dashboard "${KIKI_GADGET_SOURCE_DIR}/modules/launchpad/achievements/dashboard")
set_property(SOURCE "${ic_dashboard}/Dashboard.rc" APPEND PROPERTY OBJECT_DEPENDS
  "${ic_dashboard}/index.html" "${ic_dashboard}/dashboard.css" "${ic_dashboard}/dashboard.js")
set_property(SOURCE
  "${KIKI_GADGET_SOURCE_DIR}/resources/kiki.rc"
  "${KIKI_GADGET_SOURCE_DIR}/resources/kiki-test-update-preview.rc"
  APPEND PROPERTY OBJECT_DEPENDS "${KIKI_GADGET_SOURCE_DIR}/resources/kiki-icon.ico")
set_property(SOURCE "${KIKI_GADGET_SOURCE_DIR}/resources/kiki.rc"
  APPEND PROPERTY OBJECT_DEPENDS ${KIKI_GADGET_VERSION_INPUTS})
target_compile_features(${target} PRIVATE cxx_std_17)
target_sources(${target} PRIVATE
  $<TARGET_OBJECTS:kiki_browser_view>
  $<TARGET_OBJECTS:kiki_windows_startup>
  ../../modules/workspace/shell/BrowserToolWindow.cpp
  ../../third_party/webview2/WebView2.rc)
target_include_directories(${target} PRIVATE
  "${CMAKE_CURRENT_BINARY_DIR}"
  "${KIKI_GADGET_SOURCE_DIR}"
  "${KIKI_RUNTIME_INCLUDE_DIR}")

kiki_embed_build_identity(${target} "${KIKI_GADGET_ROOT}" kiki-gadget
  API_HEADER "${KIKI_HOST_BUILD_DIR}/generated/kiki_host_catalog.h")
# core/GadgetVersion.h reads the version from the generated KikiGadgetVersion.h.
target_compile_definitions(${target} PRIVATE KIKI_GADGET_VERSIONED=1)
target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -g1)
target_link_options(${target} PRIVATE
  -municode -static -static-libgcc -static-libstdc++)
target_link_libraries(${target} PRIVATE
  kiki_lzma
  mfuuid advapi32 bcrypt comctl32 comdlg32 crypt32 kiki_ui_rendering dwmapi gdiplus ole32 oleaut32 shell32 shlwapi uuid uxtheme version winhttp ws2_32)
kiki_configure_publisher_key(${target})
endfunction()

# Each build links exactly one entry point and edition, as for the VPX plugin.
add_executable(Kiki WIN32 "${KIKI_GADGET_MAIN_SOURCE}" "${KIKI_GADGET_EDITION_SOURCE}" "${KIKI_GADGET_ACTIONS_SOURCE}"
  "${KIKI_GADGET_UPDATE_SOURCE}")
set_target_properties(Kiki PROPERTIES OUTPUT_NAME "kiki-gadget")
kiki_gadget_full(Kiki)

# Release delivery does not need the compiler's DWARF and COFF symbol tables.
# Keep them beside the local build for diagnosis, linked by GNU debuglink, and
# strip before tests, packaging, hashing, or publishing inspect the executable.
if(CMAKE_BUILD_TYPE STREQUAL "Release")
  set(KIKI_GADGET_DEBUG_FILE "${CMAKE_CURRENT_BINARY_DIR}/kiki-gadget.exe.debug")
  add_custom_command(TARGET Kiki POST_BUILD
    COMMAND "${CMAKE_OBJCOPY}" --only-keep-debug
      "$<TARGET_FILE:Kiki>" "${KIKI_GADGET_DEBUG_FILE}"
    COMMAND "${CMAKE_STRIP}" --strip-all "$<TARGET_FILE:Kiki>"
    COMMAND "${CMAKE_OBJCOPY}"
      "--add-gnu-debuglink=${KIKI_GADGET_DEBUG_FILE}" "$<TARGET_FILE:Kiki>"
    BYPRODUCTS "${KIKI_GADGET_DEBUG_FILE}"
    COMMENT "Keeping diagnostic symbols separate from the Release executable"
    VERBATIM)
  if(BUILD_TESTING)
    add_test(NAME kiki_release_symbols
      COMMAND ${CMAKE_COMMAND}
        "-DOBJDUMP=${CMAKE_OBJDUMP}"
        "-DEXECUTABLE=$<TARGET_FILE:Kiki>"
        "-DDEBUG_FILE=${KIKI_GADGET_DEBUG_FILE}"
        -P "${KIKI_GADGET_SOURCE_DIR}/cmake/VerifyReleaseSymbols.cmake")
  endif()
endif()

set(KIKI_UPDATE_PUBLISHER_SOURCES
  ${KIKI_GADGET_SOURCE_DIR}/modules/updates/publisher/PublisherCommand.cpp
  ${KIKI_GADGET_SOURCE_DIR}/modules/updates/publisher/PublisherCrypto.cpp
  ${KIKI_GADGET_SOURCE_DIR}/modules/updates/publisher/PublisherEncoding.cpp
  ${KIKI_GADGET_SOURCE_DIR}/modules/updates/publisher/PublisherFileIO.cpp
  ${KIKI_GADGET_SOURCE_DIR}/modules/updates/publisher/PublisherOptions.cpp
  ${KIKI_GADGET_SOURCE_DIR}/modules/updates/publisher/PublisherPayload.cpp)

add_executable(kiki_update_publisher EXCLUDE_FROM_ALL
  ${KIKI_UPDATE_PUBLISHER_SOURCES}
  "${KIKI_GADGET_EDITION_SOURCE}"
  ${KIKI_SIGNED_UPDATE_OBJECTS}
  ${KIKI_JSON_OBJECTS})
set_target_properties(kiki_update_publisher PROPERTIES
  OUTPUT_NAME KikiUpdatePublisher)
target_include_directories(kiki_update_publisher PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
target_compile_features(kiki_update_publisher PRIVATE cxx_std_17)
target_compile_options(kiki_update_publisher PRIVATE
  -Wall -Wextra -Wpedantic)
target_link_options(kiki_update_publisher PRIVATE
  -municode -static -static-libgcc -static-libstdc++)
target_link_libraries(kiki_update_publisher PRIVATE bcrypt winhttp)
add_custom_target(kiki_update_publisher_contract
  COMMAND ${CMAKE_COMMAND}
    "-DOBJDUMP=${CMAKE_OBJDUMP}"
    "-DEXECUTABLE=$<TARGET_FILE:kiki_update_publisher>"
    -P "${KIKI_GADGET_SOURCE_DIR}/cmake/VerifyWindowsSystemImports.cmake"
  DEPENDS kiki_update_publisher
  COMMENT "Verifying Kiki update publisher has only Windows system imports"
  VERBATIM)

add_custom_target(kiki_windows_contract
  COMMAND ${CMAKE_COMMAND}
    "-DOBJDUMP=${CMAKE_OBJDUMP}"
    "-DEXECUTABLE=$<TARGET_FILE:Kiki>"
    -P "${KIKI_GADGET_SOURCE_DIR}/cmake/VerifyWindowsSystemImports.cmake"
  DEPENDS Kiki
  COMMENT "Verifying Kiki has only Windows system imports"
  VERBATIM)

# Keep the established repository-level build lever for workflows and
# downstream packaging scripts.
add_custom_target(kiki_desktop_contract
  DEPENDS kiki_windows_contract)

if(KIKI_GOOGLE_CLIENT_JSON)
  add_test(NAME kiki_embedded_google_registration
    COMMAND $<TARGET_FILE:Kiki> --check-release-config)
endif()

install(TARGETS Kiki RUNTIME DESTINATION .)
if(EXISTS "${KIKI_GADGET_ROOT}/THIRD_PARTY_COMPONENTS.md")
  install(FILES "${KIKI_GADGET_ROOT}/THIRD_PARTY_COMPONENTS.md"
    DESTINATION licenses
    RENAME THIRD_PARTY_COMPONENTS-kiki-gadget.md)
endif()
if(EXISTS "${KIKI_GADGET_SOURCE_DIR}/package/README.txt")
  install(FILES "${KIKI_GADGET_SOURCE_DIR}/package/README.txt"
    DESTINATION .)
endif()
