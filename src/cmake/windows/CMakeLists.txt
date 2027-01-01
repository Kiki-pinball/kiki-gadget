cmake_minimum_required(VERSION 3.25)

project(KikiGadget LANGUAGES CXX RC)

include(CTest)
if(NOT KIKI_HOST_BUILD_DIR)
  message(FATAL_ERROR "Select the matching Kiki build with KIKI_HOST_BUILD_DIR")
endif()


if(NOT WIN32)
  message(FATAL_ERROR "The Kiki application currently targets Windows only")
endif()
if(NOT MINGW)
  message(FATAL_ERROR "Build Kiki with the MSYS2 UCRT64 MinGW toolchain")
endif()

get_filename_component(KIKI_GADGET_SOURCE_DIR
  "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
get_filename_component(KIKI_GADGET_ROOT
  "${KIKI_GADGET_SOURCE_DIR}/.." ABSOLUTE)

include("${KIKI_GADGET_SOURCE_DIR}/modules/runtime/engine/Composed.cmake")
set(KIKI_RUNTIME_INCLUDE_DIR "${KIKI_GADGET_SOURCE_DIR}/runtime_abi")

# The caller's card and platform descriptors (TargetPlatforms.h).
if(NOT KIKI_GADGET_PLATFORM_DIR)
  set(KIKI_GADGET_PLATFORM_DIR "${KIKI_GADGET_SOURCE_DIR}/platforms/public")
endif()
include_directories(BEFORE "${KIKI_GADGET_PLATFORM_DIR}")

# The caller owns the executable's entry point and edition. A build
# configured from this repository alone is the public edition.
if(NOT KIKI_GADGET_MAIN_SOURCE AND NOT KIKI_GADGET_EDITION_SOURCE)
  set(KIKI_GADGET_START_SYSTEM_SOURCE "${KIKI_GADGET_SOURCE_DIR}/modules/runtime/host/StartSystem.cpp")
  set(KIKI_GADGET_ACTIONS_SOURCE "${KIKI_GADGET_SOURCE_DIR}/app/PublicTableActions.cpp")
  set(KIKI_GADGET_MAIN_SOURCE "${KIKI_GADGET_SOURCE_DIR}/app/PublicMain.cpp")
  set(KIKI_GADGET_EDITION_SOURCE "${KIKI_GADGET_SOURCE_DIR}/core/PublicEdition.cpp")
  set(KIKI_GADGET_UPDATE_SOURCE "${KIKI_GADGET_SOURCE_DIR}/app/PublicEditionUpdate.cpp")
elseif(NOT KIKI_GADGET_MAIN_SOURCE OR NOT KIKI_GADGET_EDITION_SOURCE OR
       NOT KIKI_GADGET_ACTIONS_SOURCE OR NOT KIKI_GADGET_START_SYSTEM_SOURCE OR
       NOT KIKI_GADGET_UPDATE_SOURCE)
  message(FATAL_ERROR "Supply the Gadget entry point, edition, table actions, session startup and edition update together")
endif()


include("${CMAKE_CURRENT_LIST_DIR}/cmake/Resources.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/Application.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/GoogleClient.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/Performance.cmake")

if(BUILD_TESTING)
  # Use the production archive readers, publish and rollback code. Select
  # only the objects the synthetic installation fixture actually references.
  add_library(prepared_set_test_support STATIC
    ${KIKI_ROM_SET_INSTALL_OBJECTS} ${KIKI_ROOT_INSPECTION_OBJECTS}
    ${KIKI_PACKAGE_OBJECTS} ${KIKI_PLATFORM_SUPPORT_OBJECTS}
    ${KIKI_CARD_PROVIDER_OBJECTS} ${KIKI_RAW_EXTRACTION_OBJECTS}
    ${KIKI_EXT_OBJECTS} ${KIKI_FAT_OBJECTS} ${KIKI_IMAGE_OBJECTS}
    ${KIKI_STERN_RELEASE_OBJECTS} ${KIKI_STERN_GAME_CODE_OBJECTS}
    ${KIKI_SIGNED_UPDATE_OBJECTS} ${KIKI_DOWNLOAD_OBJECTS})
  set_target_properties(prepared_set_test_support PROPERTIES LINKER_LANGUAGE CXX)
  add_executable(prepared_set_installation_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/extraction/PreparedSetInstallationTest.cpp")
  target_include_directories(prepared_set_installation_test PRIVATE
    "${KIKI_GADGET_SOURCE_DIR}" "${KIKI_RUNTIME_INCLUDE_DIR}")
  target_compile_features(prepared_set_installation_test PRIVATE cxx_std_17)
  target_link_options(prepared_set_installation_test PRIVATE -static -static-libgcc -static-libstdc++)
  target_link_libraries(prepared_set_installation_test PRIVATE prepared_set_test_support
    bcrypt crypt32 winhttp shell32 ole32 uuid version)
  add_test(NAME prepared_set_installation COMMAND prepared_set_installation_test)

  add_executable(import_paths_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/planning/ImportPathsTest.cpp"
    ${KIKI_IMPORT_PLAN_OBJECTS} ${KIKI_IMAGE_INPUT_OBJECTS} ${KIKI_IMAGE_TOOLS_OBJECTS})
  target_include_directories(import_paths_test PRIVATE
    "${KIKI_GADGET_SOURCE_DIR}" "${KIKI_RUNTIME_INCLUDE_DIR}")
  target_compile_features(import_paths_test PRIVATE cxx_std_17)
  target_link_options(import_paths_test PRIVATE -static -static-libgcc -static-libstdc++)
  target_link_libraries(import_paths_test PRIVATE prepared_set_test_support
    bcrypt crypt32 winhttp shell32 ole32 uuid version)
  add_test(NAME import_paths COMMAND import_paths_test)
  add_executable(zip_card_test "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/archive/zip/ZipCardTest.cpp")
  target_include_directories(zip_card_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}" "${KIKI_RUNTIME_INCLUDE_DIR}")
  target_compile_features(zip_card_test PRIVATE cxx_std_17)
  target_link_options(zip_card_test PRIVATE -static -static-libgcc -static-libstdc++)
  target_link_libraries(zip_card_test PRIVATE prepared_set_test_support
    bcrypt crypt32 winhttp shell32 ole32 uuid version)
  add_test(NAME zip_card COMMAND "${Python3_EXECUTABLE}" -B
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/archive/zip/ZipCardTest.py" "$<TARGET_FILE:zip_card_test>")

  add_executable(remote_diagnostics_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/runtime/sessions/remote/RemoteDiagnosticsTest.cpp"
    "${KIKI_GADGET_EDITION_SOURCE}"
    ${KIKI_REMOTE_SESSION_OBJECTS} ${KIKI_PLATFORM_SUPPORT_OBJECTS} ${KIKI_JSON_OBJECTS})
  target_include_directories(remote_diagnostics_test PRIVATE
    "${KIKI_GADGET_SOURCE_DIR}" "${KIKI_RUNTIME_INCLUDE_DIR}")
  target_compile_features(remote_diagnostics_test PRIVATE cxx_std_17)
  target_link_options(remote_diagnostics_test PRIVATE -static -static-libgcc -static-libstdc++)
  target_link_libraries(remote_diagnostics_test PRIVATE ws2_32 shell32 ole32 uuid)
  add_test(NAME remote_diagnostics COMMAND remote_diagnostics_test)
  set_tests_properties(remote_diagnostics PROPERTIES TIMEOUT 30)
  add_executable(table_registration_test "${KIKI_GADGET_SOURCE_DIR}/modules/runtime/sessions/TableRegistrationTest.cpp")
  target_compile_features(table_registration_test PRIVATE cxx_std_17)
  target_include_directories(table_registration_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
  target_link_options(table_registration_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME table_registration COMMAND table_registration_test)
  add_executable(stern_catalog_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/stern/SternGameCodeData.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/stern/SternCatalogTest.cpp")
  target_compile_features(stern_catalog_test PRIVATE cxx_std_17)
  target_include_directories(stern_catalog_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
  target_link_options(stern_catalog_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME stern_catalog COMMAND stern_catalog_test)
  add_executable(stern_manifest_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/stern/SternReleaseCatalog.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/stern/SternReleaseMatching.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/stern/SternReleaseNames.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/stern/SternReleasePresentation.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/game_download/GameDownloadPlan.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/archive/rom_set/RomSetNames.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/game_download/SternManifest.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/game_download/SternManifestTest.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/stern/SternGameCode.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/stern/SternGameCodeData.cpp")
  target_compile_features(stern_manifest_test PRIVATE cxx_std_17)
  target_include_directories(stern_manifest_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}" "${KIKI_RUNTIME_INCLUDE_DIR}")
  target_link_options(stern_manifest_test PRIVATE -static -static-libgcc -static-libstdc++)
  target_link_libraries(stern_manifest_test PRIVATE winhttp)
  add_test(NAME stern_manifest COMMAND stern_manifest_test)
  add_executable(topper_display_test
    "${KIKI_GADGET_SOURCE_DIR}/app/workspace/TopperDisplayTest.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/app/workspace/DndPhotoScene.cpp" ${KIKI_JSON_OBJECTS})
  target_link_libraries(topper_display_test PRIVATE gdiplus)
  target_compile_features(topper_display_test PRIVATE cxx_std_17)
  target_include_directories(topper_display_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
  target_link_options(topper_display_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME topper_display COMMAND topper_display_test)
  set(scripts "${KIKI_GADGET_SOURCE_DIR}/modules/vpx/table_script")
  add_executable(table_script_test "${scripts}/TableScriptIdentity.cpp" "${scripts}/TableScriptIdentityTest.cpp")
  target_compile_features(table_script_test PRIVATE cxx_std_17)
  target_link_options(table_script_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME table_script_identity COMMAND table_script_test)
  set(about "${KIKI_GADGET_SOURCE_DIR}/modules/launchpad/about")
  add_executable(contributors "${about}/ContributorCatalog.cpp" "${about}/ContributorCatalogTest.cpp")
  target_compile_features(contributors PRIVATE cxx_std_17)
  add_test(NAME contributors COMMAND contributors)
  add_executable(startup_presentation_test "${KIKI_GADGET_SOURCE_DIR}/app/StartupPresentationTest.cpp")
  target_compile_features(startup_presentation_test PRIVATE cxx_std_17)
  add_test(NAME startup_presentation COMMAND startup_presentation_test)
  add_executable(runtime_startup_status_test "${KIKI_GADGET_SOURCE_DIR}/modules/runtime/host/RuntimeStartupStatusTest.cpp")
  target_compile_features(runtime_startup_status_test PRIVATE cxx_std_17)
  add_test(NAME runtime_startup_status COMMAND runtime_startup_status_test)
  add_executable(saved_library_test "${KIKI_GADGET_SOURCE_DIR}/app/SavedLibraryTest.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/vpx/table_script/TableIntegration.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/runtime/readiness/GameReadiness.cpp")
  target_compile_features(saved_library_test PRIVATE cxx_std_20)
  target_include_directories(saved_library_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}" "${KIKI_RUNTIME_INCLUDE_DIR}")
  target_link_options(saved_library_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME saved_library COMMAND saved_library_test)
  add_executable(display_presenter_test "${KIKI_GADGET_SOURCE_DIR}/modules/runtime/host/DisplayPresenterTest.cpp")
  target_compile_features(display_presenter_test PRIVATE cxx_std_17)
  target_link_options(display_presenter_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME display_presenter COMMAND display_presenter_test)
  set_tests_properties(display_presenter PROPERTIES TIMEOUT 20)
  set(playfield_store "${KIKI_GADGET_SOURCE_DIR}/modules/workspace/tooling")
  set(playfield_hash_sources
    "${KIKI_GADGET_SOURCE_DIR}/core/SignedUpdateHashing.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/core/SignedUpdateSupport.cpp")
  add_executable(ic_game_reports_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/launchpad/achievements/GameReportsTest.cpp")
  target_compile_features(ic_game_reports_test PRIVATE cxx_std_17)
  target_link_options(ic_game_reports_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME ic_game_reports COMMAND ic_game_reports_test)
  add_executable(ic_paired_login_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/launchpad/achievements/PairedPlayerLoginTest.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/updates/installation/IniValue.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/platform/windows/WindowsUtilities.cpp")
  target_include_directories(ic_paired_login_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
  target_compile_features(ic_paired_login_test PRIVATE cxx_std_17)
  target_link_options(ic_paired_login_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME ic_paired_login COMMAND ic_paired_login_test)
  add_executable(dif_patch_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/vpx/table_script/DifPatchTest.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/updates/installation/IniValue.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/platform/windows/WindowsUtilities.cpp"
    ${KIKI_JSON_OBJECTS})
  target_include_directories(dif_patch_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
  target_compile_features(dif_patch_test PRIVATE cxx_std_17)
  target_link_options(dif_patch_test PRIVATE -municode -static -static-libgcc -static-libstdc++)
  add_test(NAME dif_patch COMMAND "${Python3_EXECUTABLE}" -B
    "${KIKI_GADGET_SOURCE_DIR}/modules/vpx/table_script/DifPatchTest.py"
    "$<TARGET_FILE:dif_patch_test>" "${KIKI_TOOL_ARCHIVE}")
  add_executable(vpmu_install_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/vpx/setup/VpmuInstallTest.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/updates/installation/IniValue.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_import/vps/VpxFile.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/vpx/table_script/TableIntegration.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/platform/windows/WindowsUtilities.cpp"
    ${KIKI_ZIP_OBJECTS})
  target_include_directories(vpmu_install_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
  target_compile_features(vpmu_install_test PRIVATE cxx_std_17)
  target_link_options(vpmu_install_test PRIVATE -municode -static -static-libgcc -static-libstdc++)
  target_link_libraries(vpmu_install_test PRIVATE ole32)
  add_test(NAME vpmu_install COMMAND "${Python3_EXECUTABLE}" -B
    "${KIKI_GADGET_SOURCE_DIR}/modules/vpx/setup/VpmuInstallTest.py"
    "$<TARGET_FILE:vpmu_install_test>" "${KIKI_TOOL_ARCHIVE}")
  add_executable(release_notes_model_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/updates/release_notes/ReleaseNotesModelTest.cpp")
  target_compile_features(release_notes_model_test PRIVATE cxx_std_17)
  target_link_options(release_notes_model_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME release_notes_model COMMAND release_notes_model_test)
  add_executable(playfield_store_test
    "${playfield_store}/PlayfieldBundleStoreTest.cpp"
    "${playfield_store}/PlayfieldBundleStore.cpp"
    "${playfield_store}/LayoutJson.cpp" ${KIKI_JSON_OBJECTS} ${playfield_hash_sources})
  target_include_directories(playfield_store_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
  target_compile_features(playfield_store_test PRIVATE cxx_std_17)
  target_link_options(playfield_store_test PRIVATE -static -static-libgcc -static-libstdc++)
  target_link_libraries(playfield_store_test PRIVATE bcrypt winhttp)
  add_test(NAME playfield_store COMMAND playfield_store_test)
  add_executable(node_lcd_bank_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/node_lcd_bank/NodeLcdBankTest.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/updates/installation/IniValue.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/updates/installation/ProfileSidecar.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/platform/windows/WindowsUtilities.cpp"
    ${KIKI_NODE_LCD_BANK_OBJECTS} ${playfield_hash_sources})
  target_include_directories(node_lcd_bank_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}" "${KIKI_RUNTIME_INCLUDE_DIR}")
  target_compile_features(node_lcd_bank_test PRIVATE cxx_std_17)
  target_link_options(node_lcd_bank_test PRIVATE -static -static-libgcc -static-libstdc++)
  target_link_libraries(node_lcd_bank_test PRIVATE bcrypt winhttp)
  add_test(NAME node_lcd_bank COMMAND node_lcd_bank_test)
  add_executable(firmware_artwork_provider_test
    "${playfield_store}/FirmwareArtworkProvider.cpp"
    "${playfield_store}/FirmwareArtworkProviderTest.cpp"
    "${playfield_store}/PlayfieldBundleStore.cpp"
    "${playfield_store}/PlayfieldBundleLayouts.cpp"
    "${playfield_store}/LayoutJson.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/playfield/BuiltInPlayfieldLayout.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/playfield/PlayfieldLayout.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/playfield/PlayfieldLayoutSerialization.cpp"
    "${KIKI_GADGET_EDITION_SOURCE}"
    ${KIKI_ROM_SET_OBJECTS} ${KIKI_ZIP_OBJECTS} ${KIKI_JSON_OBJECTS}
    ${KIKI_PLATFORM_SUPPORT_OBJECTS} ${playfield_hash_sources})
  target_include_directories(firmware_artwork_provider_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
  target_compile_features(firmware_artwork_provider_test PRIVATE cxx_std_17)
  target_link_options(firmware_artwork_provider_test PRIVATE -static -static-libgcc -static-libstdc++)
  target_link_libraries(firmware_artwork_provider_test PRIVATE bcrypt winhttp)
  add_test(NAME firmware_artwork_provider COMMAND firmware_artwork_provider_test)
  add_executable(product_edition "${KIKI_GADGET_SOURCE_DIR}/core/ProductEditionTest.cpp"
    "${KIKI_GADGET_EDITION_SOURCE}" ${KIKI_JSON_OBJECTS})
  target_include_directories(product_edition PRIVATE "${KIKI_GADGET_SOURCE_DIR}" "${KIKI_RUNTIME_INCLUDE_DIR}")
  target_compile_features(product_edition PRIVATE cxx_std_17)
  target_link_options(product_edition PRIVATE -static -static-libgcc -static-libstdc++)
  target_link_libraries(product_edition PRIVATE shell32 ole32)
  add_test(NAME product_edition COMMAND product_edition)
  # A saved public feed causes no request in an edition without public updates.
  foreach(public_updates 0 1)
    set(target feed_access_test_${public_updates})
    add_executable(${target} "${KIKI_GADGET_SOURCE_DIR}/modules/updates/sources/FeedAccessTest.cpp"
      "${KIKI_GADGET_SOURCE_DIR}/modules/updates/sources/RuntimeUpdates.cpp"
      ${KIKI_VPX_PACKAGE_SOURCE_SOURCES} ${KIKI_SIGNED_UPDATE_OBJECTS} ${KIKI_JSON_OBJECTS})
    target_compile_definitions(${target} PRIVATE KIKI_TEST_PUBLIC_UPDATES=${public_updates})
    target_include_directories(${target} PRIVATE "${KIKI_GADGET_SOURCE_DIR}" "${KIKI_RUNTIME_INCLUDE_DIR}")
    target_compile_features(${target} PRIVATE cxx_std_17)
    target_link_options(${target} PRIVATE -static -static-libgcc -static-libstdc++)
    target_link_libraries(${target} PRIVATE bcrypt crypt32 winhttp)
    kiki_configure_publisher_key(${target})
    add_test(NAME feed_access_${public_updates} COMMAND ${target})
  endforeach()
  add_executable(drive_folder_listing_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/launchpad/drive_tables/DriveFolderListingTest.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/launchpad/drive_tables/DriveFolderListing.cpp")
  target_include_directories(drive_folder_listing_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
  target_compile_features(drive_folder_listing_test PRIVATE cxx_std_17)
  target_link_options(drive_folder_listing_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME drive_folder_listing COMMAND drive_folder_listing_test)
  add_executable(legacy_settings_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/workbench/LegacySettingsTest.cpp")
  target_compile_features(legacy_settings_test PRIVATE cxx_std_17)
  target_link_options(legacy_settings_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME legacy_settings COMMAND legacy_settings_test)
  set(sync_dir "${KIKI_GADGET_SOURCE_DIR}/modules/game_library/workbench")
  add_executable(table_folder_sync_test
    "${sync_dir}/TableFolderSyncTest.cpp" "${sync_dir}/WorkbenchSelectionRepair.cpp"
    $<TARGET_OBJECTS:kiki_rom_set_names>)
  target_include_directories(table_folder_sync_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}" "${KIKI_RUNTIME_INCLUDE_DIR}")
  target_compile_features(table_folder_sync_test PRIVATE cxx_std_17)
  target_link_options(table_folder_sync_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME table_folder_sync COMMAND table_folder_sync_test)
  set(policy "${KIKI_GADGET_SOURCE_DIR}/modules/updates/policy")
  add_executable(release_version_test "${policy}/ReleaseVersionTest.cpp" "${policy}/ReleaseVersionGuard.cpp")
  target_include_directories(release_version_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
  target_compile_features(release_version_test PRIVATE cxx_std_17)
  target_compile_options(release_version_test PRIVATE -Wall -Wextra -Wpedantic)
  target_link_options(release_version_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME release_version COMMAND release_version_test)
  add_executable(public_gadget_release_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/updates/sources/PublicGadgetReleaseTest.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/updates/sources/PublicGadgetRelease.cpp" ${KIKI_JSON_OBJECTS})
  target_include_directories(public_gadget_release_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
  target_compile_features(public_gadget_release_test PRIVATE cxx_std_17)
  target_compile_options(public_gadget_release_test PRIVATE -Wall -Wextra -Wpedantic)
  target_link_options(public_gadget_release_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME public_gadget_release COMMAND public_gadget_release_test)
  if(KIKI_GADGET_EDITION_SOURCE STREQUAL "${KIKI_GADGET_SOURCE_DIR}/core/PublicEdition.cpp")
    set(update_sources "${KIKI_GADGET_SOURCE_DIR}/modules/updates/sources")
    add_executable(release_update_test
      "${update_sources}/ReleaseUpdateTest.cpp" "${update_sources}/PipelineBuild.cpp"
      "${update_sources}/PublicGadgetRelease.cpp" "${update_sources}/RuntimeUpdates.cpp"
      "${update_sources}/PipelineUpdate.cpp" "${update_sources}/PairedUpdate.cpp"
      "${KIKI_GADGET_EDITION_SOURCE}" ${KIKI_VPX_PACKAGE_SOURCE_SOURCES}
      ${KIKI_UPDATE_JOURNAL_OBJECTS} ${KIKI_PREPARED_UPDATE_INSTALLER_OBJECTS}
      ${KIKI_SIGNED_UPDATE_OBJECTS} ${KIKI_JSON_OBJECTS} ${KIKI_PLATFORM_SUPPORT_OBJECTS}
      ${KIKI_ZIP_OBJECTS} ${KIKI_PACKAGE_OBJECTS} ${KIKI_VPX_SETUP_OBJECTS} ${KIKI_FRONTEND_MAINTENANCE_OBJECTS})
    target_include_directories(release_update_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}" "${KIKI_RUNTIME_INCLUDE_DIR}")
    target_compile_features(release_update_test PRIVATE cxx_std_17)
    target_compile_options(release_update_test PRIVATE -Wall -Wextra -Wpedantic)
    target_link_options(release_update_test PRIVATE -static -static-libgcc -static-libstdc++)
    target_link_libraries(release_update_test PRIVATE bcrypt crypt32 winhttp shell32 ole32 version)
    kiki_configure_publisher_key(release_update_test)
    add_test(NAME release_update COMMAND release_update_test "$<TARGET_FILE:Kiki>")
  endif()
  if(KIKI_GITHUB_REHEARSAL)
    add_executable(github_rehearsal_test
      "${KIKI_GADGET_SOURCE_DIR}/modules/updates/download/GithubRehearsalTest.cpp"
      "${KIKI_GADGET_SOURCE_DIR}/modules/updates/sources/PipelineBuild.cpp"
      "${KIKI_GADGET_SOURCE_DIR}/modules/updates/sources/PublicGadgetRelease.cpp"
      "${KIKI_GADGET_EDITION_SOURCE}" ${KIKI_DOWNLOAD_OBJECTS} ${KIKI_SIGNED_UPDATE_OBJECTS}
      ${KIKI_JSON_OBJECTS} ${KIKI_PLATFORM_SUPPORT_OBJECTS} ${KIKI_ZIP_OBJECTS} ${KIKI_PACKAGE_OBJECTS})
    target_include_directories(github_rehearsal_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
    target_compile_features(github_rehearsal_test PRIVATE cxx_std_17)
    target_compile_definitions(github_rehearsal_test PRIVATE KIKI_GADGET_VERSIONED=1)
    target_link_options(github_rehearsal_test PRIVATE -static -static-libgcc -static-libstdc++)
    target_link_libraries(github_rehearsal_test PRIVATE bcrypt crypt32 winhttp shell32 ole32)
    kiki_configure_publisher_key(github_rehearsal_test)
    add_test(NAME github_rehearsal COMMAND github_rehearsal_test)
  endif()

  add_executable(download_cache_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/updates/download/DownloadCacheTest.cpp"
    "${KIKI_GADGET_EDITION_SOURCE}" ${KIKI_DOWNLOAD_OBJECTS} ${KIKI_SIGNED_UPDATE_OBJECTS}
    ${KIKI_JSON_OBJECTS} ${KIKI_PLATFORM_SUPPORT_OBJECTS})
  if(KIKI_GITHUB_REHEARSAL)
    target_sources(download_cache_test PRIVATE
      "${KIKI_GADGET_SOURCE_DIR}/modules/updates/sources/PipelineBuild.cpp"
      "${KIKI_GADGET_SOURCE_DIR}/modules/updates/sources/PublicGadgetRelease.cpp"
      ${KIKI_ZIP_OBJECTS} ${KIKI_PACKAGE_OBJECTS})
    target_compile_definitions(download_cache_test PRIVATE KIKI_GADGET_VERSIONED=1)
  endif()
  target_include_directories(download_cache_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
  target_compile_features(download_cache_test PRIVATE cxx_std_17)
  target_link_options(download_cache_test PRIVATE -static -static-libgcc -static-libstdc++)
  target_link_libraries(download_cache_test PRIVATE bcrypt crypt32 winhttp shell32 ole32 version)
  kiki_configure_publisher_key(download_cache_test)
  add_test(NAME download_cache COMMAND download_cache_test)
  add_executable(edition_package_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/updates/sources/EditionPackageTest.cpp"
    "${KIKI_GADGET_SOURCE_DIR}/modules/updates/sources/EditionPackage.cpp")
  target_include_directories(edition_package_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
  target_compile_features(edition_package_test PRIVATE cxx_std_17)
  target_compile_options(edition_package_test PRIVATE -Wall -Wextra -Wpedantic)
  target_link_options(edition_package_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME edition_package COMMAND edition_package_test)
  # Publishes VPX and plugin files into temporary folders with the real checks.
  add_executable(vpx_setup_publication_test
    "${KIKI_GADGET_SOURCE_DIR}/modules/vpx/setup/VpxSetupPublicationTest.cpp" "${KIKI_GADGET_EDITION_SOURCE}"
    ${KIKI_VPX_SETUP_OBJECTS} ${KIKI_PACKAGE_OBJECTS} ${KIKI_PLATFORM_SUPPORT_OBJECTS} ${KIKI_ZIP_OBJECTS}
    ${KIKI_FRONTEND_MAINTENANCE_OBJECTS} ${KIKI_JSON_OBJECTS})
  target_include_directories(vpx_setup_publication_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}" "${KIKI_RUNTIME_INCLUDE_DIR}")
  target_compile_features(vpx_setup_publication_test PRIVATE cxx_std_17)
  target_compile_options(vpx_setup_publication_test PRIVATE -Wall -Wextra -Wpedantic)
  target_link_options(vpx_setup_publication_test PRIVATE -static -static-libgcc -static-libstdc++)
  target_link_libraries(vpx_setup_publication_test PRIVATE bcrypt shell32 ole32)
  add_test(NAME vpx_setup_publication COMMAND vpx_setup_publication_test)
  add_test(NAME windows_system_imports COMMAND "${CMAKE_COMMAND}"
      "-DOBJDUMP=${CMAKE_OBJDUMP}" "-DEXECUTABLE=$<TARGET_FILE:Kiki>"
      -P "${KIKI_GADGET_SOURCE_DIR}/cmake/VerifyWindowsSystemImports.cmake")
endif()

include_directories("${CMAKE_CURRENT_BINARY_DIR}")
get_property(KIKI_BUILD_TARGETS DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(target IN LISTS KIKI_BUILD_TARGETS)
  if(NOT target STREQUAL "kiki_artwork_packs")
    add_dependencies(${target} kiki_artwork_packs)
  endif()
endforeach()
