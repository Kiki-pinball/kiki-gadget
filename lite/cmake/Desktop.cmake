include("${KIKI_GADGET_SOURCE_DIR}/modules/launchpad/about/Album.cmake")
find_package(Threads REQUIRED)
# Both platforms render the same logo as the Windows shell icon. Keep a
# single multiresolution asset and avoid a separate image codec at runtime.
set(brand_icon "${CMAKE_CURRENT_SOURCE_DIR}/src/Kiki.ico")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${brand_icon}")
# Only the first 80px DIB is needed by FLTK. Leave the high-resolution
# PNG frames in the native icon resource, outside the generated C++ header.
file(READ "${brand_icon}" ICON_BYTES LIMIT 32768 HEX)
string(REGEX REPLACE "(..)" "0x\\1," ICON_BYTES "${ICON_BYTES}")
string(REPEAT "0x..," 16 icon_line)
string(REGEX REPLACE "(${icon_line})" "\\1\n" ICON_BYTES "${ICON_BYTES}")
configure_file(cmake/Icon.h.in generated/Icon.h @ONLY)
include(cmake/Notices.cmake)

option(KIKI_LITE_STARTUP_BANNERS "Show Test ROM loading and initialization banners" ON)
set_property(SOURCE src/RomPlayer.cpp APPEND PROPERTY COMPILE_DEFINITIONS
  "KIKI_LITE_STARTUP_BANNERS=$<BOOL:${KIKI_LITE_STARTUP_BANNERS}>")
add_library(lite_ui STATIC
  src/ErrorLog.cpp
  src/Wizard.cpp
  src/Widgets.cpp
  "${gadget}/modules/launchpad/about/ContributorCatalog.cpp"
  src/Symbols.cpp
  src/SetupScreens.cpp
  src/GameScreens.cpp
  src/Games.cpp src/RomLaunch.cpp src/RomPlayer.cpp)
target_include_directories(lite_ui PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_link_libraries(lite_ui PUBLIC lite_workflow fltk::fltk Threads::Threads)
file(STRINGS "${gadget}/../VERSION" about_version LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${gadget}/../VERSION")
set_property(SOURCE src/Widgets.cpp APPEND PROPERTY COMPILE_DEFINITIONS "ABOUT_VERSION=\"${about_version}\"")
if(WIN32)
  target_sources(lite_ui PRIVATE "${gadget}/modules/launchpad/about/AboutComponents.cpp")
  target_link_libraries(lite_ui PRIVATE bcrypt)
else()
  target_link_libraries(lite_ui PRIVATE fltk_images)
endif()
target_compile_options(lite_ui PRIVATE -Wall -Wextra -Wpedantic)

add_executable(kiki-gadget-lite WIN32 MACOSX_BUNDLE src/Main.cpp)
if(KIKI_LITE_OUTPUT_NAME)
  set_target_properties(kiki-gadget-lite PROPERTIES OUTPUT_NAME "${KIKI_LITE_OUTPUT_NAME}")
elseif(NOT WIN32)
  set(KIKI_LITE_OUTPUT_NAME "kiki-gadget-lite")
elseif(WIN32 AND KIKI_LITE_PUBLIC_RELEASES)
  set(KIKI_LITE_OUTPUT_NAME "kiki-gadget-lite")
else()
  set_target_properties(kiki-gadget-lite PROPERTIES OUTPUT_NAME "kiki-gadget")
endif()
if(WIN32)
  # windres strips command-line quoting before invoking the preprocessor.
  get_target_property(lite_name kiki-gadget-lite OUTPUT_NAME)
  if(NOT lite_name)
    set(lite_name "kiki-gadget-lite")
  endif()
  file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/LiteFilename.h"
    CONTENT "#define KIKI_LITE_FILENAME \"@lite_name@.exe\\0\"\n" @ONLY)
  set_property(SOURCE src/Lite.rc APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/LiteFilename.h")
endif()
target_link_libraries(kiki-gadget-lite PRIVATE lite_ui)
target_compile_options(kiki-gadget-lite PRIVATE
  "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic>")
if(NOT WIN32)
  include(cmake/DesktopTools.cmake)
  add_library(lite_audio STATIC src/Audio.c)
  target_include_directories(lite_audio SYSTEM PUBLIC "${miniaudio_SOURCE_DIR}")
  target_compile_definitions(lite_audio PUBLIC MA_NO_DECODING MA_NO_ENCODING MA_NO_RESOURCE_MANAGER
    MA_NO_NODE_GRAPH MA_NO_ENGINE MA_NO_GENERATION MA_NO_NULL)
  target_sources(lite_ui PRIVATE src/DesktopSession.cpp src/DesktopTools.cpp)
  target_link_libraries(lite_ui PUBLIC fltk_gl lite_audio kiki_gadget_engine ${CMAKE_DL_LIBS})
endif()
if(WIN32)
  enable_language(RC)
  include("${gadget}/cmake/windows/cmake/BuildIdentity.cmake")
  kiki_embed_build_identity(kiki-gadget-lite "${gadget}/.." kiki-gadget
    API_HEADER "${KIKI_HOST_BUILD_DIR}/generated/kiki_host_catalog.h")
  target_sources(lite_ui PRIVATE src/RomTools.cpp src/Insider.cpp src/InsiderPanel.cpp src/DisplayShortcuts.cpp
    src/ChoiceWindow.cpp src/MainWindow.cpp src/UpdateMonitor.cpp)
  target_sources(kiki-gadget-lite PRIVATE src/Lite.rc)
  set_property(SOURCE src/Lite.rc APPEND PROPERTY OBJECT_DEPENDS "${brand_icon}")
  target_link_libraries(lite_ui PUBLIC shell32 ole32 uuid dwmapi)
elseif(APPLE)
  set(bundle_id "org.kiki-pinball.GadgetLite")
  if(KIKI_LITE_OUTPUT_NAME MATCHES "-private$")
    string(APPEND bundle_id ".members")
  endif()
  set_target_properties(kiki-gadget-lite PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "Kiki Gadget Lite"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${about_version}"
    MACOSX_BUNDLE_GUI_IDENTIFIER "${bundle_id}")
else()
  # The binary may be copied directly out of the build folder. All shared
  # dependencies are system libraries. FLTK itself is linked statically.
  set_target_properties(kiki-gadget-lite PROPERTIES SKIP_BUILD_RPATH TRUE)
endif()
if(NOT APPLE)
  target_link_options(kiki-gadget-lite PRIVATE $<$<CONFIG:Release,MinSizeRel>:-s>)
endif()

# The program carries its notices. Never ship or overwrite user settings.
install(TARGETS kiki-gadget-lite
  RUNTIME DESTINATION . COMPONENT Lite
  BUNDLE DESTINATION . COMPONENT Lite)
