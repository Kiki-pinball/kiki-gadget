include("${KIKI_GADGET_SOURCE_DIR}/cmake/PreparationSources.cmake")

# One shared bundle of application sources, compiled a single time.
#
# Consumers link the resulting objects instead of listing the files, so a file
# here is built once per configure rather than once per executable that needs
# it. OBJECT rather than STATIC keeps the link identical to the source list it
# replaces: every object reaches every consumer, with no archive-member
# selection to reason about.
function(kiki_source_bundle name)
  add_library(${name} OBJECT ${ARGN})
  target_compile_features(${name} PRIVATE cxx_std_17)
  target_compile_options(${name} PRIVATE -Wall -Wextra -Wpedantic)
  target_include_directories(${name} PRIVATE
    "${KIKI_GADGET_SOURCE_DIR}"
    "${KIKI_RUNTIME_INCLUDE_DIR}")
endfunction()

# Standalone controls need the renderer without pulling in popup-menu ownership.
add_library(kiki_ui_rendering STATIC
  ../../platform/windows/PopupMenu.cpp
  ../../platform/windows/style/Surface2D.cpp)
target_compile_features(kiki_ui_rendering PUBLIC cxx_std_17)
target_compile_options(kiki_ui_rendering PRIVATE -Wall -Wextra -Wpedantic)
target_include_directories(kiki_ui_rendering PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
target_link_libraries(kiki_ui_rendering PUBLIC d2d1 dwrite comctl32)

kiki_source_bundle(kiki_platform_support
  ../../platform/windows/PortablePaths.cpp
  ../../platform/windows/SessionLog.cpp
  ../../platform/windows/WindowsUtilities.cpp)
set(KIKI_PLATFORM_SUPPORT_OBJECTS
  $<TARGET_OBJECTS:kiki_platform_support>)

kiki_source_bundle(kiki_browser_view ../../platform/windows/BrowserView.cpp)
kiki_source_bundle(kiki_windows_startup ../../platform/windows/WindowsStartup.cpp)

kiki_source_bundle(kiki_windows_dialog
  ../../platform/windows/dialogs/ChoiceDialog.cpp
  ../../platform/windows/dialogs/ChoiceDialogPainting.cpp
  ../../platform/windows/dialogs/ChoiceDialogWindow.cpp
  ../../platform/windows/dialogs/Notice.cpp
  ../../platform/windows/dialogs/OwnedDialog.cpp
  ../../platform/windows/dialogs/TextEntryDialog.cpp
  ../../platform/windows/dialogs/TextInputStyle.cpp)
set(KIKI_WINDOWS_DIALOG_OBJECTS
  $<TARGET_OBJECTS:kiki_windows_dialog>)

kiki_source_bundle(kiki_json ${KIKI_PREP_JSON})
set(KIKI_JSON_OBJECTS
  $<TARGET_OBJECTS:kiki_json>)

kiki_source_bundle(kiki_command_line
  ../../app/command_line/CommandLine.cpp)
set(KIKI_COMMAND_LINE_OBJECTS
  $<TARGET_OBJECTS:kiki_command_line>)

kiki_source_bundle(kiki_checkpoint_name
  ../../modules/runtime/checkpoints/CheckpointName.cpp)
set(KIKI_CHECKPOINT_NAME_OBJECTS
  $<TARGET_OBJECTS:kiki_checkpoint_name>)

set(KIKI_LAYOUT_EDITOR_SOURCES
  ../../modules/workspace/tooling/LayoutJson.cpp
  ../../modules/workspace/tooling/PlayfieldBundleStore.cpp
  ../../modules/workspace/tooling/PlayfieldBundleLayouts.cpp
  ../../modules/workspace/tooling/PlayfieldBundleResources.cpp
  ../../modules/workspace/tooling/TopperLayoutExport.cpp
  ../../modules/workspace/tooling/TopperPresentationExport.cpp
  ../../modules/workspace/tooling/LayoutEditorServer.cpp)

kiki_source_bundle(kiki_workspace_title
  ../../modules/workspace/presentation/ManualReference.cpp
  ../../modules/workspace/presentation/WorkspaceWindowTitle.cpp)
set(KIKI_WORKSPACE_TITLE_OBJECTS
  $<TARGET_OBJECTS:kiki_workspace_title>)

kiki_source_bundle(kiki_ic_player_store
  ../../modules/diagnostics/ic_player/IcPlayerIdentity.cpp
  ../../modules/diagnostics/ic_player/IcPlayerStore.cpp
  ../../modules/diagnostics/ic_player/PlayerRecovery.cpp
  ../../modules/diagnostics/ic_player/PlayerScan.cpp)
set(KIKI_IC_PLAYER_STORE_OBJECTS
  $<TARGET_OBJECTS:kiki_ic_player_store>)

kiki_source_bundle(kiki_log_diagnostic
  ../../modules/diagnostics/logs/FileTail.cpp
  ../../modules/diagnostics/logs/LogDirectoryStatus.cpp)
set(KIKI_LOG_DIAGNOSTIC_OBJECTS
  $<TARGET_OBJECTS:kiki_log_diagnostic>
  ../../modules/diagnostics/logs/LogLocations.cpp)

kiki_source_bundle(kiki_guest_memory_edit
  ../../modules/diagnostics/memory/GuestMemoryEdit.cpp)
set(KIKI_GUEST_MEMORY_EDIT_OBJECTS
  $<TARGET_OBJECTS:kiki_guest_memory_edit>)

kiki_source_bundle(kiki_led_replay
  ../../modules/diagnostics/led_replay/RuntimeLightingPlayback.cpp
  ../../modules/diagnostics/led_replay/ProtocolKnowledge.cpp
  ../../modules/diagnostics/led_replay/LedReplay.cpp
  ../../modules/diagnostics/led_replay/LedPlayback.cpp
    ../../modules/diagnostics/led_replay/LedFadeModel.cpp
    ../../modules/diagnostics/led_replay/LedReplayReports.cpp)
set(KIKI_LED_REPLAY_OBJECTS
  $<TARGET_OBJECTS:kiki_led_replay>)

set(KIKI_LED_REPLAY_WINDOW_SOURCES
  ../../modules/diagnostics/led_replay/LedReplayRuntimeControls.cpp
  ../../modules/diagnostics/led_replay/PreviousRuntime.cpp
  ../../modules/diagnostics/led_replay/LedFadeTrace.cpp
  ../../modules/diagnostics/led_replay/LedFadeTraceWindow.cpp
  ../../modules/diagnostics/led_replay/LedReplayWindow.cpp
  ../../modules/diagnostics/led_replay/LedReplayWindowImpl.cpp
  ../../modules/diagnostics/led_replay/LedReplayWindowSupport.cpp)

kiki_source_bundle(kiki_signed_update
  ../../core/SignedUpdateHashing.cpp
  ../../core/SignedUpdateLinks.cpp
  ../../core/SignedUpdatePayload.cpp
  ../../core/SignedUpdateSupport.cpp
  ../../core/SignedUpdateVerification.cpp)
set(KIKI_SIGNED_UPDATE_OBJECTS
  $<TARGET_OBJECTS:kiki_signed_update>)

kiki_source_bundle(kiki_runtime_installation
  ../../modules/runtime/loading/RuntimeInstallation.cpp)
set(KIKI_RUNTIME_INSTALLATION_OBJECTS
  $<TARGET_OBJECTS:kiki_runtime_installation>)

kiki_source_bundle(kiki_runtime_failure_guidance
  ../../modules/runtime/loading/RuntimeFailureGuidance.cpp)
set(KIKI_RUNTIME_FAILURE_GUIDANCE_OBJECTS
  $<TARGET_OBJECTS:kiki_runtime_failure_guidance>)

kiki_source_bundle(kiki_runtime_selection
  ../../modules/runtime/loading/RuntimeSelectionResolver.cpp)
set(KIKI_RUNTIME_SELECTION_OBJECTS
  $<TARGET_OBJECTS:kiki_runtime_selection>)

kiki_source_bundle(kiki_setup_location
  ../../modules/configuration/setup/SetupLocations.cpp)
set(KIKI_SETUP_LOCATION_OBJECTS
  $<TARGET_OBJECTS:kiki_setup_location>)

kiki_source_bundle(kiki_game_readiness
  ../../modules/runtime/readiness/GameReadiness.cpp)
set(KIKI_GAME_READINESS_OBJECTS
  $<TARGET_OBJECTS:kiki_game_readiness>)

kiki_source_bundle(kiki_table_script_identity
  ../../modules/vpx/table_script/TableIntegration.cpp
  ../../modules/vpx/table_script/TableScriptIdentity.cpp)
set(KIKI_TABLE_SCRIPT_IDENTITY_OBJECTS $<TARGET_OBJECTS:kiki_table_script_identity>)

kiki_source_bundle(kiki_managed_vpx_session
  ../../modules/runtime/sessions/ManagedVpxSession.cpp)
set(KIKI_MANAGED_VPX_SESSION_OBJECTS
  $<TARGET_OBJECTS:kiki_managed_vpx_session>)

kiki_source_bundle(kiki_session_status
  ../../modules/runtime/sessions/SessionStatus.cpp)
set(KIKI_SESSION_STATUS_OBJECTS
  $<TARGET_OBJECTS:kiki_session_status>)

kiki_source_bundle(kiki_rom_association
  ../../modules/runtime/launch/RomAssociation.cpp)
set(KIKI_ROM_ASSOCIATION_OBJECTS
  $<TARGET_OBJECTS:kiki_rom_association>)

kiki_source_bundle(kiki_rom_launch
  ../../modules/runtime/launch/RomLaunch.cpp)
set(KIKI_ROM_LAUNCH_OBJECTS
  $<TARGET_OBJECTS:kiki_rom_launch>)
# Legacy option names and launch-stripped keys an edition still honours
# (see LegacySettings.h). The public edition supplies none.
set(KIKI_RUNTIME_OPTION_CATALOG "" CACHE FILEPATH "Edition runtime option aliases and stripped keys")
function(kiki_use_runtime_option_catalog target)
  if(KIKI_RUNTIME_OPTION_CATALOG)
    target_compile_definitions(${target} PRIVATE
      KIKI_RUNTIME_OPTION_CATALOG="${KIKI_RUNTIME_OPTION_CATALOG}")
  endif()
endfunction()
kiki_use_runtime_option_catalog(kiki_rom_launch)

kiki_source_bundle(kiki_visual_pinball_update
  ../../modules/vpx/setup/VisualPinballUpdate.cpp)
set(KIKI_VISUAL_PINBALL_UPDATE_OBJECTS
  $<TARGET_OBJECTS:kiki_visual_pinball_update>)

set(KIKI_VPX_PACKAGE_SOURCE_SOURCES
  ../../modules/vpx/setup/VpxPackageSource.cpp)

kiki_source_bundle(kiki_library_onboarding
  ../../modules/game_library/onboarding/LibraryOnboarding.cpp)
set(KIKI_LIBRARY_ONBOARDING_OBJECTS
  $<TARGET_OBJECTS:kiki_library_onboarding>)

kiki_source_bundle(kiki_vpx_setup
  ../../modules/vpx/setup/VpxSetupPublication.cpp
  ../../modules/vpx/setup/VpxSetupReadiness.cpp
  ../../modules/vpx/setup/TopperWindowSetup.cpp
  ../../modules/vpx/saves/SaveSnapshots.cpp)
set(KIKI_VPX_SETUP_OBJECTS
  $<TARGET_OBJECTS:kiki_vpx_setup>)

kiki_source_bundle(kiki_drive_artifact_catalog
  ../../modules/updates/sources/DriveArtifactCatalog.cpp
  ../../modules/updates/sources/DriveArtifactNames.cpp
  ../../modules/updates/sources/DriveArtifactVersions.cpp)
set(KIKI_DRIVE_ARTIFACT_CATALOG_OBJECTS
  $<TARGET_OBJECTS:kiki_drive_artifact_catalog>)

kiki_source_bundle(kiki_gadget_update_source
  ../../modules/updates/sources/GadgetUpdateSource.cpp)
set(KIKI_GADGET_UPDATE_SOURCE_OBJECTS
  $<TARGET_OBJECTS:kiki_gadget_update_source>)

set(KIKI_UPDATE_POLICY_SOURCES
  ../../modules/updates/policy/ReleaseVersionGuard.cpp
  ../../modules/updates/policy/ReleaseVersionStore.cpp)

kiki_source_bundle(kiki_release_description
  ../../modules/updates/release_notes/ReleaseDescriptions.cpp)
set(KIKI_RELEASE_DESCRIPTION_OBJECTS
  $<TARGET_OBJECTS:kiki_release_description>)

kiki_source_bundle(kiki_update_journal
  ../../modules/updates/journal/CompletedUpdateCleanup.cpp
  ../../modules/updates/journal/PreparedUpdateAttempts.cpp
  ../../modules/updates/journal/UpdateJournal.cpp)
set(KIKI_UPDATE_JOURNAL_OBJECTS
  $<TARGET_OBJECTS:kiki_update_journal>)

kiki_source_bundle(kiki_update_progress
  ../../modules/updates/journal/UpdateProgress.cpp)
set(KIKI_UPDATE_PROGRESS_OBJECTS
  $<TARGET_OBJECTS:kiki_update_progress>)

kiki_source_bundle(kiki_download
  ../../modules/updates/download/Download.cpp
  ../../modules/updates/download/WindowsHttpRequest.cpp)
set(KIKI_DOWNLOAD_OBJECTS
  $<TARGET_OBJECTS:kiki_download>)

kiki_source_bundle(kiki_frontend_maintenance
  ../../modules/vpx/companion_files/MachineTableDefaults.cpp
  ../../modules/vpx/companion_files/TableSetupReview.cpp
  ../../modules/updates/installation/IniBoolean.cpp
  ../../modules/updates/installation/IniValue.cpp
  ../../modules/updates/installation/ProfileSidecar.cpp
  ../../modules/updates/installation/SideBySideReplacement.cpp)
set(KIKI_FRONTEND_MAINTENANCE_OBJECTS
  $<TARGET_OBJECTS:kiki_frontend_maintenance>)

# Backglass lookup, install and the VPUniverse session are HWND-free and
# testable; the window bundle adds the tool window on top of them.
kiki_source_bundle(kiki_backglass
  ../../modules/game_import/archive/rar/Rar.cpp
  ../../modules/game_import/archive/sevenzip/SevenZip.cpp
  ../../platform/windows/ProtectedData.cpp
  ../../modules/launchpad/backglass/BackglassInstall.cpp
  ../../modules/launchpad/backglass/BackglassIdentity.cpp
  ../../modules/launchpad/backglass/MediaCatalog.cpp
  ../../modules/launchpad/backglass/MediaSourceIdentity.cpp
  ../../modules/launchpad/backglass/MediaLegacySources.cpp
  ../../modules/launchpad/backglass/DirectB2sWriter.cpp
  ../../modules/launchpad/backglass/ForumDownloadPage.cpp
  ../../modules/launchpad/backglass/ForumDownloadSummary.cpp
  ../../modules/launchpad/backglass/ForumSession.cpp
  ../../modules/launchpad/backglass/TopperImageInstall.cpp
  ../../modules/launchpad/backglass/TopperInstall.cpp
  ../../modules/launchpad/backglass/TopperMedia.cpp
  ../../modules/launchpad/backglass/TopperLibrary.cpp
  ../../modules/launchpad/backglass/TopperManagerModel.cpp
  ../../modules/launchpad/backglass/TopperVideoFormat.cpp
  ../../modules/launchpad/backglass/TransliteImage.cpp
  ../../modules/launchpad/backglass/TransliteLibrary.cpp
  ../../modules/launchpad/backglass/VpsDatabase.cpp
  ../../modules/launchpad/backglass/VpsTopperSearch.cpp
  # base64 and utf8 for the .directb2s payload, rather than a second copy.
  ../../modules/updates/publisher/PublisherEncoding.cpp)
set(KIKI_BACKGLASS_OBJECTS
  $<TARGET_OBJECTS:kiki_backglass>)

set(KIKI_BACKGLASS_WINDOW_SOURCES
  ../../modules/launchpad/backglass/BackglassActions.cpp
  ../../modules/launchpad/backglass/BackglassPageDetails.cpp
  ../../modules/launchpad/backglass/BackglassThumbnails.cpp
  ../../modules/launchpad/backglass/BackglassView.cpp
  ../../modules/launchpad/backglass/BackglassLayout.cpp
  ../../modules/launchpad/backglass/KikiDriveFetch.cpp
  ../../modules/launchpad/backglass/RomSource.cpp
  ../../modules/launchpad/backglass/TopperActivation.cpp
  ../../modules/launchpad/backglass/TopperManagerDialog.cpp
  ../../modules/launchpad/backglass/TopperManagerDialogActions.cpp
  ../../modules/launchpad/backglass/TopperManagerSource.cpp
  ../../modules/launchpad/backglass/TopperDriveSource.cpp
  ../../modules/launchpad/backglass/TopperSource.cpp
  ../../modules/launchpad/backglass/TopperVideoConversion.cpp
  ../../modules/launchpad/backglass/TransliteSource.cpp
  ../../modules/launchpad/backglass/BackglassWindow.cpp)

# The Drive folder scrape and game-folder matching are HWND-free and
# testable; the window bundle adds the "Tables on Kiki's Google Drive" tool.
kiki_source_bundle(kiki_drive_tables
  ../../modules/launchpad/drive_tables/DriveFolderListing.cpp)
set(KIKI_DRIVE_TITLE_CATALOG "" CACHE FILEPATH "Additional remastered Drive folder titles")
if(KIKI_DRIVE_TITLE_CATALOG)
  target_compile_definitions(kiki_drive_tables PRIVATE KIKI_DRIVE_TITLE_CATALOG="${KIKI_DRIVE_TITLE_CATALOG}")
endif()
set(KIKI_DRIVE_TABLES_OBJECTS
  $<TARGET_OBJECTS:kiki_drive_tables>)

set(KIKI_DRIVE_TABLES_WINDOW_SOURCES
  ../../modules/launchpad/drive_tables/DriveTablesActions.cpp
  ../../modules/launchpad/drive_tables/DriveTablesView.cpp
  ../../modules/launchpad/drive_tables/DriveTablesWindow.cpp)

# ext, ZIP and the runtime host use the same Windows guidance. Reference
# one object from each bundle, retaining the application's diagnostic symbols.
kiki_source_bundle(kiki_case_guidance
  ../../modules/game_import/filesystem/ext/ExtCaseSensitiveGuidance.cpp)
target_compile_options(kiki_case_guidance PRIVATE -g1)
include(${CMAKE_CURRENT_LIST_DIR}/RuntimeHostSources.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/WorkspaceSources.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/ApplicationShellSources.cmake)

kiki_source_bundle(kiki_stern_release ${KIKI_PREP_STERN_RELEASE})
set(KIKI_STERN_RELEASE_CATALOG "" CACHE FILEPATH "Additional Stern release rows")
if(KIKI_STERN_RELEASE_CATALOG)
  target_compile_definitions(kiki_stern_release PRIVATE
    KIKI_STERN_RELEASE_CATALOG="${KIKI_STERN_RELEASE_CATALOG}")
endif()
set(KIKI_STERN_RELEASE_OBJECTS
  $<TARGET_OBJECTS:kiki_stern_release>)

kiki_source_bundle(kiki_stern_game_code
  ../../modules/game_library/stern/SternGameCode.cpp
  "${KIKI_PREP_STERN_CATALOG}")
target_include_directories(kiki_stern_game_code PRIVATE ../../modules/game_library/stern)
set(KIKI_STERN_GAME_CODE_OBJECTS
  $<TARGET_OBJECTS:kiki_stern_game_code>)

kiki_source_bundle(kiki_game_discovery
  ../../modules/game_library/discovery/GameDiscoveryFilesystem.cpp
  ../../modules/game_library/discovery/InstalledGameDiscovery.cpp
  ../../modules/game_library/discovery/TableDiscovery.cpp)
set(KIKI_GAME_DISCOVERY_OBJECTS
  $<TARGET_OBJECTS:kiki_game_discovery>)

kiki_source_bundle(kiki_import_plan
  ../../modules/game_import/planning/ArchiveImportPlanning.cpp
  ../../modules/game_import/planning/ImportPlan.cpp
  ../../modules/game_import/planning/ImportPlanFilesystem.cpp
  ../../modules/game_import/planning/ImportPlanRendering.cpp)
set(KIKI_IMPORT_PLAN_OBJECTS
  $<TARGET_OBJECTS:kiki_import_plan>)

# The Stern download plan is HWND-free and testable; the window bundle adds
# the tool window on top of it.
kiki_source_bundle(kiki_stern_download
  ../../modules/game_import/stern_download/SternDownloadPlan.cpp
  ../../modules/game_import/stern_download/SternManifest.cpp)
set(KIKI_STERN_DOWNLOAD_OBJECTS
  $<TARGET_OBJECTS:kiki_stern_download>)

set(KIKI_STERN_DOWNLOAD_WINDOW_SOURCES
  ../../modules/game_import/stern_download_window/SternDownloadActions.cpp
  ../../modules/game_import/stern_download_window/SternDownloadView.cpp
  ../../modules/game_import/stern_download_window/SternDownloadWindow.cpp)

kiki_source_bundle(kiki_download_source
  ../../modules/game_import/download_source/DownloadSource.cpp)
set(KIKI_DOWNLOAD_SOURCE_OBJECTS
  $<TARGET_OBJECTS:kiki_download_source>)

kiki_source_bundle(kiki_nearby_folder
  ../../modules/game_library/paths/NearbyFolder.cpp)
set(KIKI_NEARBY_FOLDER_OBJECTS
  $<TARGET_OBJECTS:kiki_nearby_folder>)

kiki_source_bundle(kiki_relink
  ../../modules/game_import/relink/RelinkJunctions.cpp
  ../../modules/game_import/relink/RelinkPaths.cpp
  ../../modules/game_import/relink/RelinkRepair.cpp
  ../../modules/game_import/relink/TableStorage.cpp
  ../../modules/game_import/relink/StorageCopy.cpp)
set(KIKI_RELINK_OBJECTS
  $<TARGET_OBJECTS:kiki_relink>)

kiki_source_bundle(kiki_crypto
  ../../modules/game_import/encryption/Crypto.cpp)
set(KIKI_CRYPTO_OBJECTS
  $<TARGET_OBJECTS:kiki_crypto>)

set(KIKI_CARD_PROVIDER_OBJECTS "")
if(KIKI_CARD_PROVIDER_SOURCES)
  kiki_source_bundle(kiki_card_provider ${KIKI_CARD_PROVIDER_SOURCES})
  set(KIKI_CARD_PROVIDER_OBJECTS $<TARGET_OBJECTS:kiki_card_provider>)
endif()

kiki_source_bundle(kiki_ext
  ../../modules/game_import/filesystem/ext/ExtExtraction.cpp
  ${KIKI_PREP_EXT})
set(KIKI_EXT_OBJECTS
  $<TARGET_OBJECTS:kiki_ext>
  $<TARGET_OBJECTS:kiki_case_guidance>)

kiki_source_bundle(kiki_fat
  ../../modules/game_import/filesystem/fat/FatExtraction.cpp
  ${KIKI_PREP_FAT})
set(KIKI_FAT_OBJECTS
  $<TARGET_OBJECTS:kiki_fat>)

kiki_source_bundle(kiki_image
  ../../modules/game_import/images/Image.cpp)
set(KIKI_IMAGE_OBJECTS
  $<TARGET_OBJECTS:kiki_image>)

kiki_source_bundle(kiki_image_input
  ../../modules/game_import/images/ImageInput.cpp)
set(KIKI_IMAGE_INPUT_OBJECTS
  $<TARGET_OBJECTS:kiki_image_input>)

kiki_source_bundle(kiki_image_tools
  ../../modules/game_import/images/ImageExtraction.cpp
  ../../modules/game_import/images/ImageInspection.cpp
  ../../modules/game_import/images/ImageToolsSupport.cpp
  ../../modules/game_import/images/ImageVerification.cpp)
set(KIKI_IMAGE_TOOLS_OBJECTS
  $<TARGET_OBJECTS:kiki_image_tools>)

kiki_source_bundle(kiki_package
  ../../modules/game_import/package/PackageFileAccess.cpp
  ../../modules/game_import/package/PackageHashing.cpp
  ${KIKI_PREP_PACKAGE})
set(KIKI_PACKAGE_OBJECTS
  $<TARGET_OBJECTS:kiki_package>)

kiki_source_bundle(kiki_zip
  ../../modules/game_import/archive/zip/ZipArchiveOperations.cpp
  ${KIKI_PREP_ZIP})
set(KIKI_ZIP_OBJECTS
  $<TARGET_OBJECTS:kiki_zip>
  $<TARGET_OBJECTS:kiki_case_guidance>)

kiki_source_bundle(kiki_rom_bundle
  ../../modules/game_import/archive/rom_bundle/RomBundle.cpp)
set(KIKI_ROM_BUNDLE_OBJECTS
  $<TARGET_OBJECTS:kiki_rom_bundle>)

# The archive reader and writer do not depend on the name catalog.
kiki_source_bundle(kiki_rom_set ${KIKI_PREP_ROM_SET})
set(KIKI_ROM_SET_CATALOG "" CACHE FILEPATH "Additional ROM set name entries")
function(kiki_add_rom_set_names target)
  kiki_source_bundle(${target} ../../modules/game_import/archive/rom_set/RomSetNames.cpp)
  if(KIKI_ROM_SET_CATALOG)
    target_compile_definitions(${target} PRIVATE KIKI_ROM_SET_CATALOG="${KIKI_ROM_SET_CATALOG}")
  endif()
endfunction()
kiki_add_rom_set_names(kiki_rom_set_names)
if(BUILD_TESTING)
  kiki_add_rom_set_names(kiki_rom_set_fixture_names)
  target_compile_definitions(kiki_rom_set_fixture_names PRIVATE KIKI_ROM_SET_TEST_FIXTURES)
endif()
set(KIKI_ROM_SET_OBJECTS
  $<TARGET_OBJECTS:kiki_rom_set>
  $<TARGET_OBJECTS:kiki_rom_set_names>)
kiki_source_bundle(kiki_rom_set_install
  ../../modules/game_import/extraction/ArchiveInstallation.cpp
  ${KIKI_PREP_SET_INSTALL})
set(KIKI_ROM_SET_INSTALL_OBJECTS
  $<TARGET_OBJECTS:kiki_rom_set_install>)

kiki_source_bundle(kiki_format
  ../../modules/game_import/formats/ImageBinInspection.cpp
  ../../modules/game_import/formats/FormatSupport.cpp)
set(KIKI_FORMAT_OBJECTS
  $<TARGET_OBJECTS:kiki_format>)

kiki_source_bundle(kiki_raw_extraction
  ../../modules/game_import/extraction/AllPartitionExtraction.cpp
  ../../modules/game_import/extraction/KikiPartitionSelection.cpp
  ../../modules/game_import/extraction/RawImageExtractionSupport.cpp)
set(KIKI_RAW_EXTRACTION_OBJECTS
  $<TARGET_OBJECTS:kiki_raw_extraction>)

if(NOT KIKI_HOST_BUILD_DIR)
  set(legacy_game_package ../../modules/runtime/packages/NativeGamePackage.cpp)
endif()
kiki_source_bundle(kiki_root_inspection
  ${legacy_game_package}
  ../../modules/game_library/inspection/RootInspection.cpp
  ../../modules/game_library/inspection/LibraryInspection.cpp
  ../../modules/game_library/inspection/InspectionFormatting.cpp
  ${KIKI_PREP_ROOT_INSPECTION})
# A self-contained Spike 2 ROM set is inspected in place, so the set reader
# travels with the inspection; targets carrying both bundles link one copy.
set(KIKI_ROOT_INSPECTION_OBJECTS
  $<TARGET_OBJECTS:kiki_root_inspection>
  ${KIKI_JSON_OBJECTS}
  ${KIKI_ROM_SET_OBJECTS}
  ${KIKI_ZIP_OBJECTS})

kiki_source_bundle(kiki_workbench
  ../../modules/game_library/workbench/Workbench.cpp
  ../../modules/game_library/workbench/WorkbenchFileSupport.cpp
  ../../modules/game_library/workbench/WorkbenchSettings.cpp
  ../../modules/game_library/workbench/WorkbenchSelectionRepair.cpp
  ../../modules/game_library/workbench/WorkbenchPlacement.cpp
  ../../modules/game_library/workbench/WorkbenchCatalog.cpp
  ../../modules/game_library/workbench/WorkbenchSnapshots.cpp
  ../../modules/game_library/workbench/WorkbenchPublishing.cpp
  ../../modules/game_library/workbench/WorkbenchWorkspace.cpp)
kiki_use_runtime_option_catalog(kiki_workbench)
set(KIKI_WORKBENCH_OBJECTS
  $<TARGET_OBJECTS:kiki_workbench>)

kiki_source_bundle(kiki_google_account
  ../../modules/download_accounts/GoogleOAuthProtocol.cpp
  ../../modules/download_accounts/GoogleDriveFiles.cpp)
set(KIKI_GOOGLE_ACCOUNT_OBJECTS
  $<TARGET_OBJECTS:kiki_google_account>
  # This source embeds publisher registration only for Kiki. Compile it per
  # consumer so tests never inherit the real client or local publisher state.
  ../../modules/download_accounts/GoogleDriveAccount.cpp)

# Bundles folded out of the executables that used to list these files directly.
# Each one is linked by exactly the targets that listed it.

kiki_source_bundle(kiki_about_view
  ../../modules/launchpad/about/AboutComponents.cpp
  ../../modules/launchpad/about/AboutPainting.cpp)
set(KIKI_ABOUT_VIEW_OBJECTS
  $<TARGET_OBJECTS:kiki_about_view>)

kiki_source_bundle(kiki_achievements_view
  ../../modules/launchpad/achievements/AchievementLibrary.cpp
  ../../modules/launchpad/achievements/AchievementsView.cpp)
set(KIKI_ACHIEVEMENTS_VIEW_OBJECTS
  $<TARGET_OBJECTS:kiki_achievements_view>)

kiki_source_bundle(kiki_advanced_session
  ../../modules/runtime/sessions/advanced/AdvancedSessionDiagnostics.cpp
  ../../modules/runtime/sessions/advanced/AdvancedSessionEvidence.cpp
  ../../modules/runtime/sessions/advanced/AdvancedSessionGuestMemory.cpp
  ../../modules/runtime/sessions/advanced/AdvancedSessionJson.cpp
  ../../modules/runtime/sessions/advanced/AdvancedSessionOutputs.cpp
  ../../modules/runtime/sessions/advanced/AdvancedSessionState.cpp)
set(KIKI_ADVANCED_SESSION_OBJECTS
  $<TARGET_OBJECTS:kiki_advanced_session>)

kiki_source_bundle(kiki_contributor_catalog
  ../../modules/launchpad/about/ContributorCatalog.cpp)
set(KIKI_CONTRIBUTOR_CATALOG_OBJECTS
  $<TARGET_OBJECTS:kiki_contributor_catalog>)

kiki_source_bundle(kiki_custom_artwork
  ../../modules/launchpad/artwork/ArtworkDownload.cpp
  ../../modules/launchpad/artwork/CustomArtwork.cpp)
set(KIKI_CUSTOM_ARTWORK_OBJECTS
  $<TARGET_OBJECTS:kiki_custom_artwork>)

kiki_source_bundle(kiki_node_lcd_bank
  ../../modules/game_library/node_lcd_bank/NodeLcdCache.cpp
  ../../modules/game_library/node_lcd_bank/NodeLcdBank.cpp)
set(KIKI_NODE_LCD_BANK_OBJECTS $<TARGET_OBJECTS:kiki_node_lcd_bank>)


kiki_source_bundle(kiki_firmware_playfield
  ../../modules/game_library/playfield/FirmwareDeviceRecords.cpp
  ../../modules/game_library/playfield/FirmwarePlayfieldArtwork.cpp)
set(KIKI_FIRMWARE_PLAYFIELD_OBJECTS
  $<TARGET_OBJECTS:kiki_firmware_playfield>)

kiki_source_bundle(kiki_game_presentation
  ../../modules/launchpad/dashboard/GamePresentation.cpp)
set(KIKI_GAME_PRESENTATION_OBJECTS
  $<TARGET_OBJECTS:kiki_game_presentation>)

kiki_source_bundle(kiki_playfield_layout
  ../../modules/game_library/playfield/BuiltInPlayfieldLayout.cpp
  ../../modules/game_library/playfield/PlayfieldLayout.cpp
  ../../modules/game_library/playfield/PlayfieldLayoutSerialization.cpp)
set(KIKI_PLAYFIELD_LAYOUT_OBJECTS
  $<TARGET_OBJECTS:kiki_playfield_layout>)


kiki_source_bundle(kiki_prepared_update_installer
  ../../core/PreparedUpdateInstaller.cpp)
set(KIKI_PREPARED_UPDATE_INSTALLER_OBJECTS
  $<TARGET_OBJECTS:kiki_prepared_update_installer>)

kiki_source_bundle(kiki_remote_session
  ../../modules/runtime/sessions/remote/RemoteProtocolFields.cpp
  ../../modules/runtime/sessions/remote/RemoteSessionCommands.cpp
  ../../modules/runtime/sessions/remote/RemoteSessionConnection.cpp
  ../../modules/runtime/sessions/remote/RemoteSessionEvents.cpp
  ../../modules/runtime/sessions/remote/RemoteSessionLifecycle.cpp
  ../../modules/runtime/sessions/remote/RemoteSessionRequests.cpp)
set(KIKI_REMOTE_SESSION_OBJECTS
  $<TARGET_OBJECTS:kiki_remote_session>)

kiki_source_bundle(kiki_scenario_catalog
  ../../modules/playtest/ScenarioBasicCommands.cpp
  ../../modules/playtest/ScenarioCatalog.cpp
  ../../modules/playtest/ScenarioCatalogJson.cpp
  ../../modules/playtest/ScenarioCatalogStorage.cpp
  ../../modules/playtest/ScenarioChoiceCommands.cpp
  ../../modules/playtest/ScenarioCommandParsing.cpp
  ../../modules/playtest/ScenarioDiagnosticCommands.cpp
  ../../modules/playtest/ScenarioDisplayCommands.cpp
  ../../modules/playtest/ScenarioManifestSteps.cpp
  ../../modules/playtest/ScenarioOutputCommands.cpp
  ../../modules/playtest/ScenarioStateCommands.cpp)
set(KIKI_SCENARIO_CATALOG_OBJECTS
  $<TARGET_OBJECTS:kiki_scenario_catalog>)

kiki_source_bundle(kiki_scenario_runner
  ../../modules/playtest/ScenarioRunner.cpp
  ../../modules/playtest/ScenarioRunnerActiveWaits.cpp
  ../../modules/playtest/ScenarioRunnerEvidence.cpp
  ../../modules/playtest/ScenarioRunnerInputs.cpp
  ../../modules/playtest/ScenarioRunnerInteractions.cpp
  ../../modules/playtest/ScenarioRunnerMatching.cpp
  ../../modules/playtest/ScenarioRunnerState.cpp
  ../../modules/playtest/ScenarioRunnerControls.cpp)
set(KIKI_SCENARIO_RUNNER_OBJECTS
  $<TARGET_OBJECTS:kiki_scenario_runner>)

kiki_source_bundle(kiki_tool_window_frame
  ../../modules/workspace/shell/ToolWindowChrome.cpp
  ../../modules/workspace/shell/ToolWindowFrame.cpp)
set(KIKI_TOOL_WINDOW_FRAME_OBJECTS
  $<TARGET_OBJECTS:kiki_tool_window_frame>)

kiki_source_bundle(kiki_tool_window_theme
  ../../platform/windows/style/Palette.cpp)
set(KIKI_TOOL_WINDOW_THEME_OBJECTS
  $<TARGET_OBJECTS:kiki_tool_window_theme>)
# Standalone controls also need the palette functions used by Surface2D.
target_sources(kiki_ui_rendering PRIVATE ${KIKI_TOOL_WINDOW_THEME_OBJECTS})

kiki_source_bundle(kiki_video_conversion ../../platform/windows/VideoConversion.cpp)
