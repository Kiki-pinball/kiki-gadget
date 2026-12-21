if(KIKI_CATALOG_DIR)
  # Each model's bundle keeps layout.json byte for byte equal to the Kiki
  # profile it was synced from; see tools/layoutgen/README.md.
  set(KIKI_DEADPOOL_PLAYFIELD_LAYOUT
    "${KIKI_CATALOG_DIR}/playfields/DEADPOOL_LE/layout.json")
  # The Lights view keys devices by manual id, so it needs each built-in
  # model's inventory to map the address-keyed layout back to manual ids.
  set(KIKI_DEADPOOL_PLAYFIELD_INVENTORY
    "${KIKI_CATALOG_DIR}/playfields/DEADPOOL_LE/inventory.json")
  foreach(layout IN ITEMS
      KIKI_DEADPOOL_PLAYFIELD_LAYOUT KIKI_DEADPOOL_PLAYFIELD_INVENTORY)
    if(NOT EXISTS "${${layout}}")
      message(FATAL_ERROR "Required built-in playfield resource is missing: ${${layout}}")
    endif()
    file(TO_CMAKE_PATH "${${layout}}" ${layout})
  endforeach()
  configure_file(
    "${KIKI_GADGET_SOURCE_DIR}/app/resources/PlayfieldProfiles.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/PlayfieldProfiles.rc" @ONLY)

  set(KIKI_PLAYFIELD_PROFILES "${CMAKE_CURRENT_BINARY_DIR}/PlayfieldProfiles.rc")

  # Optional catalogs contribute JSON only.
  set(KIKI_PLAYFIELD_BUNDLE_DIR
    "${KIKI_CATALOG_DIR}/playfields")
  file(GLOB_RECURSE KIKI_PLAYFIELD_BUNDLE_FILES CONFIGURE_DEPENDS
    RELATIVE "${KIKI_PLAYFIELD_BUNDLE_DIR}"
    "${KIKI_PLAYFIELD_BUNDLE_DIR}/*.json")
else()
  set(KIKI_PLAYFIELD_BUNDLE_DIR "${CMAKE_CURRENT_BINARY_DIR}/empty-playfields")
  file(MAKE_DIRECTORY "${KIKI_PLAYFIELD_BUNDLE_DIR}")
endif()

include("${KIKI_GADGET_SOURCE_DIR}/cmake/PlayfieldDefaults.cmake")
list(REMOVE_ITEM KIKI_PLAYFIELD_BUNDLE_FILES ${KIKI_PLAYFIELD_DEFAULTS})
list(APPEND KIKI_PLAYFIELD_BUNDLE_FILES ${KIKI_PLAYFIELD_DEFAULTS})
set(KIKI_PLAYFIELD_BUNDLE_RESOURCES
  "${CMAKE_CURRENT_BINARY_DIR}/PlayfieldBundles.rc")
set(KIKI_PLAYFIELD_BUNDLE_RC "#include <windows.h>\n")
include("${CMAKE_CURRENT_LIST_DIR}/PlayfieldRuntime.cmake")
kiki_playfield_runtime()
list(APPEND KIKI_PLAYFIELD_BUNDLE_INPUTS ${KIKI_DRAWING_INPUTS})
string(APPEND KIKI_PLAYFIELD_BUNDLE_RC "${KIKI_DRAWING_RC}")
set(generator "${KIKI_GADGET_SOURCE_DIR}/../tools/playfield_manuals.py")
list(APPEND KIKI_PLAYFIELD_BUNDLE_INPUTS "${generator}")
string(APPEND KIKI_PLAYFIELD_BUNDLE_RC "KIKI_PLAYFIELD_GENERATOR RCDATA \"${generator}\"\n")
set(notice "${KIKI_GADGET_SOURCE_DIR}/third_party/playfield/SOURCES.md")
list(APPEND KIKI_PLAYFIELD_BUNDLE_INPUTS "${notice}")
string(APPEND KIKI_PLAYFIELD_BUNDLE_RC "KIKI_DRAWING_SOURCES RCDATA \"${notice}\"\n")
set(KIKI_PLAYFIELD_BUNDLE_HEADER
  "#pragma once\nstruct PlayfieldBundleFile { const char *path; const wchar_t *id; };\nstatic constexpr PlayfieldBundleFile kPlayfieldBundleFiles[] = {\n")
set(KIKI_PLAYFIELD_BUNDLE_ID 9600)
foreach(bundle IN LISTS KIKI_PLAYFIELD_BUNDLE_FILES)
  if(bundle IN_LIST KIKI_PLAYFIELD_DEFAULTS)
    set(input "${KIKI_PLAYFIELD_DEFAULT_DIR}/${bundle}")
  else()
    set(input "${KIKI_PLAYFIELD_BUNDLE_DIR}/${bundle}")
  endif()
  list(APPEND KIKI_PLAYFIELD_BUNDLE_INPUTS "${input}")
  file(SHA256 "${input}" bundle_hash)
  if(NOT DEFINED KIKI_PLAYFIELD_RESOURCE_${bundle_hash})
    set(KIKI_PLAYFIELD_RESOURCE_${bundle_hash}
      "KIKI_PF_BUNDLE_${KIKI_PLAYFIELD_BUNDLE_ID}")
    string(APPEND KIKI_PLAYFIELD_BUNDLE_RC
      "${KIKI_PLAYFIELD_RESOURCE_${bundle_hash}} RCDATA \"${input}\"\n")
    math(EXPR KIKI_PLAYFIELD_BUNDLE_ID "${KIKI_PLAYFIELD_BUNDLE_ID}+1")
  endif()
  string(APPEND KIKI_PLAYFIELD_BUNDLE_HEADER
    "{\"${bundle}\", L\"${KIKI_PLAYFIELD_RESOURCE_${bundle_hash}}\"},\n")
endforeach()
string(APPEND KIKI_PLAYFIELD_BUNDLE_HEADER "};\n")
file(CONFIGURE OUTPUT "${KIKI_PLAYFIELD_BUNDLE_RESOURCES}"
  CONTENT "${KIKI_PLAYFIELD_BUNDLE_RC}" @ONLY)
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/PlayfieldBundles.h"
  CONTENT "${KIKI_PLAYFIELD_BUNDLE_HEADER}" @ONLY)
set_property(SOURCE "${KIKI_PLAYFIELD_BUNDLE_RESOURCES}" PROPERTY
  OBJECT_DEPENDS "${KIKI_PLAYFIELD_BUNDLE_INPUTS}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${KIKI_PLAYFIELD_BUNDLE_INPUTS})

# The editor page (HTML, scripts, stylesheet) is embedded the same way and
# served by the Gadget's own loopback HTTP server.
set(KIKI_LAYOUT_EDITOR_ASSET_DIR
  "${KIKI_GADGET_SOURCE_DIR}/app/resources/layout_editor")
file(GLOB_RECURSE KIKI_LAYOUT_EDITOR_ASSET_FILES CONFIGURE_DEPENDS
  RELATIVE "${KIKI_LAYOUT_EDITOR_ASSET_DIR}"
  "${KIKI_LAYOUT_EDITOR_ASSET_DIR}/*")
set(KIKI_LAYOUT_EDITOR_ASSET_RESOURCES
  "${CMAKE_CURRENT_BINARY_DIR}/LayoutEditorAssets.rc")
set(KIKI_LAYOUT_EDITOR_ASSET_RC "#include <windows.h>\n")
set(KIKI_LAYOUT_EDITOR_ASSET_HEADER
  "#pragma once\nstruct LayoutEditorAsset { const char *path; const wchar_t *id; };\nstatic constexpr LayoutEditorAsset kLayoutEditorAssets[] = {\n")
set(KIKI_LAYOUT_EDITOR_ASSET_ID 9700)
foreach(asset IN LISTS KIKI_LAYOUT_EDITOR_ASSET_FILES)
  list(APPEND KIKI_LAYOUT_EDITOR_ASSET_INPUTS
    "${KIKI_LAYOUT_EDITOR_ASSET_DIR}/${asset}")
  string(APPEND KIKI_LAYOUT_EDITOR_ASSET_RC
    "KIKI_LE_ASSET_${KIKI_LAYOUT_EDITOR_ASSET_ID} RCDATA \"${KIKI_LAYOUT_EDITOR_ASSET_DIR}/${asset}\"\n")
  string(APPEND KIKI_LAYOUT_EDITOR_ASSET_HEADER
    "{\"${asset}\", L\"KIKI_LE_ASSET_${KIKI_LAYOUT_EDITOR_ASSET_ID}\"},\n")
  math(EXPR KIKI_LAYOUT_EDITOR_ASSET_ID "${KIKI_LAYOUT_EDITOR_ASSET_ID}+1")
endforeach()
string(APPEND KIKI_LAYOUT_EDITOR_ASSET_HEADER "};\n")
file(CONFIGURE OUTPUT "${KIKI_LAYOUT_EDITOR_ASSET_RESOURCES}"
  CONTENT "${KIKI_LAYOUT_EDITOR_ASSET_RC}" @ONLY)
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/LayoutEditorAssets.h"
  CONTENT "${KIKI_LAYOUT_EDITOR_ASSET_HEADER}" @ONLY)
set_property(SOURCE "${KIKI_LAYOUT_EDITOR_ASSET_RESOURCES}" PROPERTY
  OBJECT_DEPENDS "${KIKI_LAYOUT_EDITOR_ASSET_INPUTS}")
