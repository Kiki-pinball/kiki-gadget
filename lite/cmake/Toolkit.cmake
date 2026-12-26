# FLTK uses native windowing and file choosers. Only the base widget
# library is linked. A local FLTK source directory also works offline.
include(FetchContent)
foreach(setting BUILD_FLUID BUILD_FLTK_OPTIONS BUILD_FORMS BUILD_TEST
                BUILD_EXAMPLES BUILD_HTML_DOCS BUILD_PDF_DOCS BACKEND_WAYLAND
                OPTION_PRINT_SUPPORT OPTION_SVG)
  set(FLTK_${setting} OFF CACHE BOOL "" FORCE)
endforeach()
set(FLTK_BUILD_GL ON CACHE BOOL "" FORCE)
# Pull PCM at the device clock. No codecs, resource manager or mixer.
FetchContent_Declare(miniaudio
  URL https://codeload.github.com/mackron/miniaudio/tar.gz/refs/tags/0.11.25
  URL_HASH SHA256=b900edcffe979816e2560a0580b9b1216d674b4f17fbadeca8f777a7f8ab0274
  SOURCE_SUBDIR unused)
FetchContent_MakeAvailable(miniaudio)
FetchContent_Declare(fltk
  URL https://github.com/fltk/fltk/releases/download/release-1.4.5/fltk-1.4.5-source.tar.gz
  URL_HASH SHA256=eede1fb2b8e9c2e581e77082e15252145855c79aad30070ee3b24aabe2f926f1)
FetchContent_GetProperties(fltk)
if(NOT fltk_POPULATED)
  cmake_policy(PUSH)
  if(POLICY CMP0169)
    cmake_policy(SET CMP0169 OLD)
  endif()
  FetchContent_Populate(fltk)
  cmake_policy(POP)
  add_subdirectory("${fltk_SOURCE_DIR}" "${fltk_BINARY_DIR}" EXCLUDE_FROM_ALL)
endif()
