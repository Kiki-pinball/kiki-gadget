cmake_minimum_required(VERSION 3.25)
project(kiki_gadget_lite LANGUAGES C CXX)
include(CTest)
if(NOT KIKI_HOST_BUILD_DIR)
  message(FATAL_ERROR "Select the matching Kiki build with KIKI_HOST_BUILD_DIR")
endif()
add_compile_options("$<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:-Os>"
  "$<$<COMPILE_LANGUAGE:C,CXX>:-ffunction-sections;-fdata-sections>")
if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  # MinGW libstdc++ provides the C1/C2 string constructors. GCC's size
  # optimizer can otherwise call a merged C4 constructor missing from the ABI.
  add_compile_options("$<$<COMPILE_LANGUAGE:CXX>:-fno-declone-ctor-dtor>")
endif()

# Configure this directory directly. No desktop shell, SDK checkout, private
# catalog, runtime, media, browser engine or account is needed by this target.
get_filename_component(gadget "${CMAKE_CURRENT_SOURCE_DIR}/../src" ABSOLUTE)
set(KIKI_GADGET_SOURCE_DIR "${gadget}")
include("${KIKI_GADGET_SOURCE_DIR}/modules/runtime/engine/Composed.cmake")
include("${gadget}/cmake/PreparationSources.cmake")
set(import "${gadget}/modules/game_import")
set(library "${gadget}/modules/game_library")
set(vpx "${gadget}/modules/vpx/setup")
set(updates "${gadget}/modules/updates")
if(NOT KIKI_LITE_EDITION_SOURCE)
  set(KIKI_LITE_EDITION_SOURCE "${gadget}/core/PublicEdition.cpp")
  set(KIKI_GADGET_PLATFORM_DIR "${gadget}/platforms/public")
elseif(NOT KIKI_GADGET_PLATFORM_DIR OR NOT KIKI_LITE_OUTPUT_NAME)
  message(FATAL_ERROR "A Lite edition needs platform descriptors and a distinct application name")
endif()
add_library(kiki_prepare STATIC
  ${KIKI_PREP_JSON}
  ${KIKI_PREP_STERN_RELEASE}
  ${KIKI_CARD_PROVIDER_SOURCES}
  ${KIKI_PREP_EXT}
  ${KIKI_PREP_FAT}
  ${KIKI_PREP_PACKAGE}
  ${KIKI_PREP_ZIP}
  ${KIKI_PREP_ROM_SET}
  ${KIKI_PREP_ROOT_INSPECTION}
  ${vpx}/VpxSetupReadiness.cpp
  ${vpx}/VpxSetupPublication.cpp
  "${KIKI_LITE_EDITION_SOURCE}"
  ${import}/archive/rom_set/RomSetNames.cpp
  ${import}/extraction/KikiPartitionSelection.cpp
  ${KIKI_PREP_SET_INSTALL}
  ${import}/images/Image.cpp
  ${import}/stern_download/SternDownloadPlan.cpp
  ${library}/stern/SternGameCode.cpp
  "${KIKI_PREP_STERN_CATALOG}")
target_include_directories(kiki_prepare PRIVATE "${library}/stern")
target_include_directories(kiki_prepare PUBLIC "${gadget}" "${gadget}/runtime_abi" "${KIKI_GADGET_PLATFORM_DIR}")
target_compile_features(kiki_prepare PUBLIC cxx_std_20)
if(WIN32)
  if(NOT MINGW OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Use the MSYS2 UCRT64 MinGW toolchain for Windows.")
  endif()
  target_sources(kiki_prepare PRIVATE
    ${gadget}/platform/windows/WindowsUtilities.cpp
    ${gadget}/core/SignedUpdateHashing.cpp
    ${gadget}/core/SignedUpdateLinks.cpp
    ${gadget}/core/SignedUpdatePayload.cpp
    ${gadget}/core/SignedUpdateSupport.cpp
    ${gadget}/core/SignedUpdateVerification.cpp
    ${vpx}/VpxPackageSource.cpp
    ${import}/archive/zip/ZipArchiveOperations.cpp
    ${import}/encryption/Crypto.cpp
    ${import}/filesystem/ext/ExtCaseSensitiveGuidance.cpp
    ${import}/filesystem/ext/ExtExtraction.cpp
    ${import}/package/PackageFileAccess.cpp
    ${import}/package/PackageHashing.cpp
    ${updates}/download/Download.cpp
    ${updates}/download/WindowsHttpRequest.cpp
    ${updates}/sources/DriveArtifactNames.cpp
    ${updates}/sources/DriveArtifactVersions.cpp
    ${vpx}/VisualPinballUpdate.cpp)
  include("${updates}/security/PublisherKey.cmake")
  kiki_configure_publisher_key(kiki_prepare)
  target_link_libraries(kiki_prepare PUBLIC bcrypt winhttp version)
  target_link_options(kiki_prepare INTERFACE -static -static-libgcc -static-libstdc++ -Wl,--stack,8388608)
else()
  find_package(OpenSSL REQUIRED COMPONENTS Crypto)
  find_package(CURL REQUIRED)
  target_sources(kiki_prepare PRIVATE ${gadget}/platform/posix/ImportCrypto.cpp)
  target_link_libraries(kiki_prepare PUBLIC OpenSSL::Crypto CURL::libcurl)
endif()
target_compile_options(kiki_prepare PRIVATE -Wall -Wextra -Wpedantic)
if(APPLE)
  target_link_options(kiki_prepare INTERFACE -Wl,-dead_strip)
else()
  target_link_options(kiki_prepare INTERFACE -Wl,--gc-sections)
endif()

include(cmake/Toolkit.cmake)
include(cmake/Starter.cmake)

add_library(lite_workflow STATIC src/Preferences.cpp src/Setup.cpp src/Table.cpp src/Bundle.cpp src/Updates.cpp)
option(KIKI_LITE_PUBLIC_RELEASES "Check Kiki's public GitHub Releases on request" OFF)
target_sources(lite_workflow PRIVATE src/PublicRelease.cpp)
if(WIN32 AND (KIKI_GITHUB_REHEARSAL OR KIKI_PUBLIC_PREVIEW))
  set(KIKI_LITE_PUBLIC_RELEASES ON)
endif()
if(KIKI_LITE_PUBLIC_RELEASES)
  target_compile_definitions(lite_workflow PRIVATE KIKI_LITE_PUBLIC_RELEASES)
endif()
include(cmake/Bundle.cmake)
if(WIN32)
  target_sources(lite_workflow PRIVATE src/Windows.cpp src/Actions.cpp "${updates}/sources/PipelineBuild.cpp"
    "${updates}/sources/PublicGadgetRelease.cpp"
    "${vpx}/VisualPinballBuild.cpp" "${updates}/sources/RuntimeUpdates.cpp")
  # Honor existing development caches from before Full shared this feed.
  if(KIKI_LITE_RUNTIME_FEED AND NOT DEFINED KIKI_RUNTIME_FEED)
    set(KIKI_RUNTIME_FEED "${KIKI_LITE_RUNTIME_FEED}")
  endif()
  include("${KIKI_GADGET_SOURCE_DIR}/cmake/PipelineBuild.cmake")
  if(KIKI_LITE_OUTPUT_NAME AND (KIKI_LITE_PUBLIC_RELEASES OR KIKI_DEFAULT_UPDATE_FEED OR
      KIKI_RUNTIME_FEED OR KIKI_BUILD_ORIGIN OR KIKI_BUILD_RUN_NUMBER OR KIKI_LITE_PACKAGE))
    message(FATAL_ERROR "A separate Lite edition cannot use a public update source")
  endif()
  include("${gadget}/cmake/GadgetVersion.cmake")
  set_property(SOURCE src/Lite.rc APPEND PROPERTY OBJECT_DEPENDS ${KIKI_GADGET_VERSION_INPUTS})
  set_property(SOURCE src/Lite.rc APPEND PROPERTY INCLUDE_DIRECTORIES
    "${CMAKE_CURRENT_BINARY_DIR}" "${gadget}/resources")
  target_include_directories(lite_workflow PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated/kiki_prepare")
  set_property(SOURCE src/Updates.cpp APPEND PROPERTY COMPILE_DEFINITIONS "LITE_VERSION=L\"${KIKI_GADGET_VERSION}\"")
  # The update check orders public releases by this version.
  set_property(SOURCE "${KIKI_GADGET_SOURCE_DIR}/modules/updates/sources/PipelineBuild.cpp"
    APPEND PROPERTY COMPILE_DEFINITIONS "KIKI_GADGET_VERSION=\"${KIKI_GADGET_VERSION}\"")
else()
  target_sources(lite_workflow PRIVATE src/Posix.cpp src/Transfer.cpp)
endif()
target_link_libraries(lite_workflow PUBLIC kiki_prepare)
target_include_directories(lite_workflow PUBLIC src PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_options(lite_workflow PRIVATE -Wall -Wextra -Wpedantic)
include(cmake/Desktop.cmake)
if(BUILD_TESTING)
  add_executable(lite_prepared_set_installation_test
    "${import}/extraction/PreparedSetInstallationTest.cpp")
  target_link_libraries(lite_prepared_set_installation_test PRIVATE kiki_prepare)
  add_test(NAME lite_prepared_set_installation COMMAND lite_prepared_set_installation_test)
  add_executable(lite_game_status_test tests/GameStatusTest.cpp)
  add_dependencies(lite_game_status_test lite_prepared_set_installation_test)
  target_include_directories(lite_game_status_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
  target_link_libraries(lite_game_status_test PRIVATE lite_workflow)
  add_test(NAME lite_game_status COMMAND lite_game_status_test)
endif()
if(NOT WIN32)
  target_compile_definitions(kiki-gadget-lite PRIVATE KIKI_LITE_VERSION="${about_version}")
  if(KIKI_LITE_PUBLIC_RELEASES)
    if(NOT KIKI_LITE_EDITION_SOURCE STREQUAL "${gadget}/core/PublicEdition.cpp")
      message(FATAL_ERROR "Only Public Lite kits can follow the public releases")
    endif()
    target_sources(lite_workflow PRIVATE src/KitUpdate.cpp)
    target_compile_definitions(kiki_prepare PUBLIC KIKI_KIT_UPDATES)
    target_compile_definitions(lite_workflow PRIVATE KIKI_KIT_VERSION="${about_version}")
    if(BUILD_TESTING)
      add_executable(lite_kit_update_test tests/KitUpdateTest.cpp)
      target_link_libraries(lite_kit_update_test PRIVATE lite_ui)
      target_compile_definitions(lite_kit_update_test PRIVATE KIKI_KIT_VERSION="${about_version}")
      add_test(NAME lite_kit_update COMMAND lite_kit_update_test)
    endif()
  endif()
  if(BUILD_TESTING)
    add_executable(lite_desktop_session_test tests/DesktopSessionTest.cpp)
    # Native kits build this target explicitly before running all Lite tests.
    add_dependencies(lite_desktop_session_test lite_game_status_test)
    target_link_libraries(lite_desktop_session_test PRIVATE lite_ui)
    add_test(NAME lite_desktop_session COMMAND lite_desktop_session_test)
    add_test(NAME lite_release_identity COMMAND kiki-gadget-lite --release-identity)
  endif()
endif()
if(WIN32)
  add_subdirectory("${gadget}/cmake/windows" rom-tools EXCLUDE_FROM_ALL)
  target_link_libraries(lite_ui PUBLIC lite_rom_tools)
endif()

if(BUILD_TESTING AND WIN32)
    if(KIKI_LITE_EDITION_SOURCE STREQUAL "${gadget}/core/PublicEdition.cpp")
      add_executable(lite_windows_update_test tests/WindowsUpdateTest.cpp "${vpx}/VisualPinballUpdateTest.rc")
      target_link_libraries(lite_windows_update_test PRIVATE lite_workflow shell32 ole32)
      add_test(NAME lite_windows_update COMMAND lite_windows_update_test "$<TARGET_FILE:kiki-gadget-lite>")
    endif()
    add_test(NAME lite_system_imports COMMAND "${CMAKE_COMMAND}"
      "-DOBJDUMP=${CMAKE_OBJDUMP}" "-DEXECUTABLE=$<TARGET_FILE:kiki-gadget-lite>"
      -P "${gadget}/cmake/VerifyWindowsSystemImports.cmake")
endif()
