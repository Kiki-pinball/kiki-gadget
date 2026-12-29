include("${KIKI_GADGET_SOURCE_DIR}/modules/launchpad/about/Album.cmake")
include("${KIKI_GADGET_SOURCE_DIR}/modules/updates/security/PublisherKey.cmake")

# Only the reviewed data export and original Kiki images ship with Gadget.
# Private scenario inputs must never select a different badge or avatar set.
set(KIKI_CATALOG_DIR "" CACHE PATH "Optional local scenarios and playfields")
include("${CMAKE_CURRENT_LIST_DIR}/InsiderResources.cmake")

include("${KIKI_GADGET_SOURCE_DIR}/cmake/GadgetVersion.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${KIKI_GADGET_ROOT}/release-notes/latest.json")

set(KIKI_GADGET_PLAYTEST_DIR "${KIKI_GADGET_ROOT}/tools/playtest")


if(KIKI_CATALOG_DIR)
  set(KIKI_GADGET_SCENARIO_ARCHIVE
    "${KIKI_CATALOG_DIR}/scenario_manifest.zip")
  set(KIKI_GADGET_SCENARIO_MANIFEST
    "${CMAKE_CURRENT_BINARY_DIR}/scenario_manifest.json")
  if(NOT EXISTS "${KIKI_GADGET_SCENARIO_ARCHIVE}")
    message(FATAL_ERROR
      "Required embedded scenario manifest is missing: ${KIKI_GADGET_SCENARIO_ARCHIVE}")
  endif()

  add_custom_command(
    OUTPUT "${KIKI_GADGET_SCENARIO_MANIFEST}"
    COMMAND "${CMAKE_COMMAND}" -E tar xf "${KIKI_GADGET_SCENARIO_ARCHIVE}"
    DEPENDS "${KIKI_GADGET_SCENARIO_ARCHIVE}"
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    COMMENT "Unpacking the embedded Gadget scenario catalog"
    VERBATIM)
  file(TO_CMAKE_PATH "${KIKI_GADGET_SCENARIO_ARCHIVE}"
    KIKI_GADGET_SCENARIO_MANIFEST_RESOURCE)
  configure_file(
    "${KIKI_GADGET_SOURCE_DIR}/app/resources/ScenarioManifest.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/ScenarioManifest.rc" @ONLY)
  # windres does not track files referenced by RCDATA. Recompile the resource
  # whenever the reviewed archive changes. The unpacked JSON is a test input;
  # embedding it would expand this resource from 0.4 MiB to over 14 MiB.
  set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/ScenarioManifest.rc"
    PROPERTIES OBJECT_DEPENDS
      "${KIKI_GADGET_SCENARIO_ARCHIVE}")
  set(KIKI_SCENARIO_RESOURCES "${CMAKE_CURRENT_BINARY_DIR}/ScenarioManifest.rc" "${KIKI_GADGET_SCENARIO_MANIFEST}")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/PlayfieldResources.cmake")
file(TO_CMAKE_PATH
  "${KIKI_GADGET_ROOT}/release-notes/latest.json"
  KIKI_GADGET_RELEASE_DESCRIPTIONS_RESOURCE)
file(READ "${KIKI_GADGET_ROOT}/release-notes/latest.json"
  KIKI_GADGET_RELEASE_DESCRIPTIONS_JSON)
string(JSON KIKI_GADGET_RELEASE_DESCRIPTIONS_GADGET_VERSION GET
  "${KIKI_GADGET_RELEASE_DESCRIPTIONS_JSON}" gadget version)
if(NOT KIKI_GADGET_RELEASE_DESCRIPTIONS_GADGET_VERSION STREQUAL
    KIKI_GADGET_VERSION)
  message(FATAL_ERROR
    "release-notes/latest.json gadget version must match VERSION")
endif()
# Full carries the release text even when a previous updater supplied only a
# one-line summary. Optional edition notes are supplied by the composing host.
set(notes_dir "${KIKI_GADGET_SOURCE_DIR}/modules/updates/release_notes")
set(notes_page "${CMAKE_CURRENT_BINARY_DIR}/ReleaseNotes.html")
set(marked_js "${KIKI_GADGET_SOURCE_DIR}/third_party/workshop/marked.js")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${marked_js}" "${notes_dir}/ReleaseNotes.js")
file(READ "${marked_js}" KIKI_NOTES_MARKED)
file(READ "${notes_dir}/ReleaseNotes.js" KIKI_NOTES_RENDERER)
configure_file("${notes_dir}/ReleaseNotes.html.in" "${notes_page}" @ONLY)

set(notes_inputs "${KIKI_GADGET_RELEASE_DESCRIPTIONS_RESOURCE}" "${notes_page}")
set(KIKI_NOTES_RESOURCES "")
function(kiki_embed_notes id directory)
  set(path "${directory}/v${KIKI_GADGET_VERSION}.md")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
  if(EXISTS "${path}")
    set(KIKI_NOTES_RESOURCES "${KIKI_NOTES_RESOURCES}${id} RCDATA \"${path}\"\n" PARENT_SCOPE)
    set(notes_inputs "${notes_inputs};${path}" PARENT_SCOPE)
  endif()
endfunction()
kiki_embed_notes(9203 "${KIKI_GADGET_ROOT}/release-notes")
if(KIKI_GADGET_EDITION_NOTES_DIR)
  kiki_embed_notes(9204 "${KIKI_GADGET_EDITION_NOTES_DIR}")
endif()
configure_file("${notes_dir}/ReleaseDescriptions.rc.in"
  "${CMAKE_CURRENT_BINARY_DIR}/ReleaseDescriptions.rc" @ONLY)
set_property(SOURCE "${CMAKE_CURRENT_BINARY_DIR}/ReleaseDescriptions.rc"
  PROPERTY OBJECT_DEPENDS "${notes_inputs}")

# The score model can use the catalogue without optional logos.
set(KIKI_SCORE_LOGO_DIR "${KIKI_GADGET_SOURCE_DIR}/app/resources/game_logos")
file(GLOB KIKI_SCORE_LOGOS CONFIGURE_DEPENDS "${KIKI_SCORE_LOGO_DIR}/*.png")
set(KIKI_SCORE_RESOURCES "${CMAKE_CURRENT_BINARY_DIR}/ScoreLogos.rc")
set(KIKI_SCORE_RC "KIKI_SCORE_CATALOGUE RCDATA \"${KIKI_SCORE_CATALOG}\"\n")
foreach(logo IN LISTS KIKI_SCORE_LOGOS)
  get_filename_component(game "${logo}" NAME_WE)
  string(APPEND KIKI_SCORE_RC "KIKI_SCORE_LOGO_${game} RCDATA \"${logo}\"\n")
endforeach()
file(CONFIGURE OUTPUT "${KIKI_SCORE_RESOURCES}" CONTENT "${KIKI_SCORE_RC}" @ONLY)
set_property(SOURCE "${KIKI_SCORE_RESOURCES}" PROPERTY OBJECT_DEPENDS
  "${KIKI_SCORE_CATALOG};${KIKI_SCORE_LOGOS}")

# Only the verified download metadata is needed to build Gadget.
set(KIKI_ARTWORK_INDEX "${KIKI_GADGET_SOURCE_DIR}/modules/launchpad/artwork/pack-index.json")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ArtworkPacks.h"
  COMMAND "${Python3_EXECUTABLE}" "${KIKI_GADGET_ROOT}/tools/package_artwork.py"
    --index "${KIKI_ARTWORK_INDEX}"
    --header "${CMAKE_CURRENT_BINARY_DIR}/ArtworkPacks.h"
  DEPENDS "${KIKI_ARTWORK_INDEX}" "${KIKI_GADGET_ROOT}/tools/package_artwork.py"
  VERBATIM)
add_custom_target(kiki_artwork_packs DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/ArtworkPacks.h")

set(KIKI_TOOL_ARCHIVE "${KIKI_GADGET_ROOT}/packaging/vpxtool/vpxtool-windows-x86_64-v0.40.4.zip")
file(SHA256 "${KIKI_TOOL_ARCHIVE}" KIKI_TOOL_HASH)
if(NOT KIKI_TOOL_HASH STREQUAL "5c8216866fedc3de7414858bf67792c8743d2f3408f9440cf12206a0eee28292")
  message(FATAL_ERROR "Bundled vpxtool archive checksum mismatch")
endif()
set(KIKI_WORKSHOP_LICENSES "${KIKI_GADGET_SOURCE_DIR}/third_party/workshop")
set(KIKI_TOOL_RESOURCES "${CMAKE_CURRENT_BINARY_DIR}/TableTool.rc")
file(CONFIGURE OUTPUT "${KIKI_TOOL_RESOURCES}" CONTENT
  "KIKI_COPYING RCDATA \"${KIKI_GADGET_ROOT}/COPYING\"\nKIKI_VPXTOOL_ARCHIVE RCDATA \"${KIKI_TOOL_ARCHIVE}\"\nKIKI_VPXTOOL_LICENSE RCDATA \"${KIKI_GADGET_ROOT}/packaging/vpxtool/LICENSE.txt\"\nKIKI_MARKED_LICENSE RCDATA \"${KIKI_WORKSHOP_LICENSES}/marked-LICENSE.txt\"\nKIKI_HIGHLIGHT_LICENSE RCDATA \"${KIKI_WORKSHOP_LICENSES}/highlight-LICENSE.txt\"\n" @ONLY)
set_property(SOURCE "${KIKI_TOOL_RESOURCES}" PROPERTY OBJECT_DEPENDS
  "${KIKI_GADGET_ROOT}/COPYING;${KIKI_TOOL_ARCHIVE};${KIKI_GADGET_ROOT}/packaging/vpxtool/LICENSE.txt;${KIKI_WORKSHOP_LICENSES}/marked-LICENSE.txt;${KIKI_WORKSHOP_LICENSES}/highlight-LICENSE.txt")

# The in-app guide and repository workflow have one canonical source.
set(KIKI_AUTHORING_GUIDE_PATH "${KIKI_GADGET_ROOT}/docs/vpx/authoring-guide.md")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${KIKI_AUTHORING_GUIDE_PATH}")
file(READ "${KIKI_AUTHORING_GUIDE_PATH}" KIKI_AUTHORING_GUIDE)
string(FIND "${KIKI_AUTHORING_GUIDE}" ")KIKI_GUIDE\"" KIKI_AUTHORING_DELIMITER)
if(NOT KIKI_AUTHORING_DELIMITER EQUAL -1)
  message(FATAL_ERROR "Authoring guide contains the reserved embedding delimiter")
endif()
configure_file("${KIKI_GADGET_SOURCE_DIR}/modules/vpx/authoring/TableAuthoringGuide.h.in"
  "${CMAKE_CURRENT_BINARY_DIR}/TableAuthoringGuide.h" @ONLY)

# Standalone builds embed the same reviewed publication as the public site.
set(KIKI_WORKSHOP_MANIFEST "${KIKI_GADGET_ROOT}/docs/vpx/guidance.snapshot.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${KIKI_WORKSHOP_MANIFEST}")
file(READ "${KIKI_WORKSHOP_MANIFEST}" KIKI_WORKSHOP_CATALOG)
string(FIND "${KIKI_WORKSHOP_CATALOG}" ")WORKSHOP\"" DELIMITER)
if(NOT DELIMITER EQUAL -1)
  message(FATAL_ERROR "Reserved delimiter in guidance snapshot")
endif()
configure_file("${KIKI_GADGET_SOURCE_DIR}/modules/vpx/authoring/TableGuidanceCatalogData.h.in"
  "${CMAKE_CURRENT_BINARY_DIR}/TableGuidanceCatalogData.h" @ONLY)

# Verify vendored artifacts; builds never download dependencies.
file(READ "${KIKI_GADGET_SOURCE_DIR}/third_party/workshop/provenance.json" WORKSHOP_PROVENANCE)
string(JSON ARTIFACT_COUNT LENGTH "${WORKSHOP_PROVENANCE}" files)
math(EXPR ARTIFACT_LAST "${ARTIFACT_COUNT}-1")
foreach(INDEX RANGE ${ARTIFACT_LAST})
  string(JSON ARTIFACT GET "${WORKSHOP_PROVENANCE}" files ${INDEX} file)
  string(JSON EXPECTED GET "${WORKSHOP_PROVENANCE}" files ${INDEX} sha256)
  file(SHA256 "${KIKI_GADGET_SOURCE_DIR}/third_party/workshop/${ARTIFACT}" ACTUAL)
  if(NOT ACTUAL STREQUAL EXPECTED)
    message(FATAL_ERROR "Workshop dependency hash mismatch: ${ARTIFACT}")
  endif()
endforeach()
# Offline document renderer: pinned, licensed libraries; no runtime downloads.
set(WORKSHOP_SCRIPTS "")
foreach(FILE marked.js highlight.js vbscript.js)
  set(PATH "${KIKI_GADGET_SOURCE_DIR}/third_party/workshop/${FILE}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PATH}")
  file(READ "${PATH}" SCRIPT)
  string(APPEND WORKSHOP_SCRIPTS "${SCRIPT}\n")
endforeach()
set(PATH "${KIKI_GADGET_SOURCE_DIR}/modules/vpx/authoring/TableGuidanceDocument.js")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PATH}")
file(READ "${PATH}" WORKSHOP_RENDERER)
configure_file("${KIKI_GADGET_SOURCE_DIR}/modules/vpx/authoring/TableGuidanceDocumentAssets.h.in"
  "${CMAKE_CURRENT_BINARY_DIR}/TableGuidanceDocumentAssets.h" @ONLY)
