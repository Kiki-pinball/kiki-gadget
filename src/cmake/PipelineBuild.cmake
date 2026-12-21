set(KIKI_RUNTIME_FEED "${KIKI_RUNTIME_FEED}" CACHE STRING "Optional signed Windows runtime feed")
if(KIKI_RUNTIME_FEED)
  if(NOT KIKI_RUNTIME_FEED MATCHES "^https://[a-zA-Z0-9.-]+/[a-zA-Z0-9._/-]+$")
    message(FATAL_ERROR "Expected an HTTPS runtime feed URL without credentials or query parameters")
  endif()
  set_property(SOURCE "${KIKI_GADGET_SOURCE_DIR}/modules/updates/sources/RuntimeUpdates.cpp"
    APPEND PROPERTY COMPILE_DEFINITIONS "KIKI_RUNTIME_FEED=L\"${KIKI_RUNTIME_FEED}\"")
endif()

# A download origin is public information. Never pass a write credential here.
set(KIKI_BUILD_ORIGIN "$ENV{GADGET_BUILD_ORIGIN}" CACHE STRING "Optional HTTPS portable build origin")
if(KIKI_BUILD_ORIGIN)
  if(NOT KIKI_BUILD_ORIGIN MATCHES "^https://[a-zA-Z0-9][-a-zA-Z0-9.]*[.][a-zA-Z]+$")
    message(FATAL_ERROR "Expected a build origin with HTTPS and a hostname only")
  endif()
  set_property(SOURCE "${KIKI_GADGET_SOURCE_DIR}/modules/updates/sources/PipelineBuild.cpp"
    APPEND PROPERTY COMPILE_DEFINITIONS "KIKI_BUILD_ORIGIN=L\"${KIKI_BUILD_ORIGIN}\"")
endif()
# The nested MSYS2 login shell on Windows can drop Actions variables.
# Cache the explicit workflow input so a Ninja reconfigure retains it.
set(KIKI_BUILD_RUN_NUMBER "$ENV{GITHUB_RUN_NUMBER}" CACHE STRING "Actions build number")
if(NOT KIKI_BUILD_RUN_NUMBER STREQUAL "")
  if(NOT KIKI_BUILD_RUN_NUMBER MATCHES "^[1-9][0-9]*$")
    message(FATAL_ERROR "Expected a positive Actions build number")
  endif()
  message(STATUS "Portable Actions build number ${KIKI_BUILD_RUN_NUMBER}")
  set_property(SOURCE "${KIKI_GADGET_SOURCE_DIR}/modules/updates/sources/PipelineBuild.cpp"
    APPEND PROPERTY COMPILE_DEFINITIONS "GADGET_ACTION_RUN=${KIKI_BUILD_RUN_NUMBER}")
endif()

# This mode is local to the two Public preview builds. Never assign a fake
# Actions build number or change the update source of a separately built edition.
option(KIKI_GITHUB_REHEARSAL "Read Kiki releases with the local GitHub CLI" OFF)
option(KIKI_PUBLIC_PREVIEW "Check public releases in unnumbered Windows tester builds" OFF)
if(KIKI_GITHUB_REHEARSAL AND KIKI_PUBLIC_PREVIEW)
  message(FATAL_ERROR "Choose either public downloads or authenticated rehearsal")
endif()
if(KIKI_GITHUB_REHEARSAL OR KIKI_PUBLIC_PREVIEW)
  if(NOT WIN32 OR NOT KIKI_BUILD_PREVIEW OR NOT "$ENV{KIKI_LOCAL_PREVIEW}" STREQUAL "1"
      OR DEFINED ENV{CI} OR DEFINED ENV{GITHUB_ACTIONS} OR KIKI_BUILD_RUN_NUMBER
      OR KIKI_BUILD_ORIGIN OR KIKI_RUNTIME_FEED OR KIKI_LITE_OUTPUT_NAME OR KIKI_UPDATE_PUBLIC_KEY_FILE
      OR NOT KIKI_DEFAULT_UPDATE_FEED STREQUAL "https://github.com/Kiki-pinball/kiki/releases/latest/download/kiki-stable-feed.json")
    message(FATAL_ERROR "Preview updates require a local Public Windows preview")
  endif()
  if(TARGET kiki_download AND KIKI_GADGET_EDITION_SOURCE STREQUAL "${KIKI_GADGET_SOURCE_DIR}/core/PublicEdition.cpp")
    set(rehearsal_target kiki_download)
  elseif(TARGET kiki_prepare AND KIKI_LITE_EDITION_SOURCE STREQUAL "${KIKI_GADGET_SOURCE_DIR}/core/PublicEdition.cpp")
    set(rehearsal_target kiki_prepare)
  else()
    message(FATAL_ERROR "Preview updates require a Public edition")
  endif()
  set(update_dir "${KIKI_GADGET_SOURCE_DIR}/modules/updates")
  if(KIKI_GITHUB_REHEARSAL)
    message(STATUS "Local GitHub release rehearsal enabled (gh auth, github.com)")
    target_sources(${rehearsal_target} PRIVATE "${update_dir}/download/GithubRehearsal.cpp")
    set_property(SOURCE "${update_dir}/download/Download.cpp"
      APPEND PROPERTY COMPILE_DEFINITIONS KIKI_GITHUB_REHEARSAL=1)
  else()
    message(STATUS "Public preview updates enabled (anonymous HTTPS)")
  endif()
  set_property(SOURCE "${update_dir}/sources/PipelineBuild.cpp"
    "${update_dir}/sources/RuntimeUpdates.cpp" "${update_dir}/sources/FeedAccessTest.cpp"
    APPEND PROPERTY COMPILE_DEFINITIONS KIKI_PREVIEW_UPDATES=1)
endif()
