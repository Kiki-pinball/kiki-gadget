# Both Windows editions carry the original CPython archive in RCDATA.
# A supplied directory is strictly offline and is never modified.
set(KIKI_PLAYFIELD_ARCHIVE_DIR "" CACHE PATH "Pre-fetched Windows drawing tool archives")

function(kiki_playfield_runtime)
  set(lock "${KIKI_GADGET_SOURCE_DIR}/third_party/playfield/windows.json")
  file(READ "${lock}" pins)
  set(inputs "${lock}")
  set(directory "${KIKI_PLAYFIELD_ARCHIVE_DIR}")
  if(NOT directory)
    set(directory "${CMAKE_BINARY_DIR}/playfield-archives")
    file(MAKE_DIRECTORY "${directory}")
  endif()
  set(rc "")
  set(rows "")
  foreach(folder IN ITEMS python)
    foreach(field IN ITEMS url size sha256 tree)
      string(JSON ${field} GET "${pins}" "${folder}" "${field}")
    endforeach()
    get_filename_component(filename "${url}" NAME)
    set(archive "${directory}/${filename}")
    if(NOT EXISTS "${archive}")
      if(KIKI_PLAYFIELD_ARCHIVE_DIR)
        message(FATAL_ERROR "Missing offline drawing tool archive: ${archive}")
      endif()
      message(STATUS "Fetching ${filename} for the Windows playfield tools")
      file(DOWNLOAD "${url}" "${archive}.part"
        EXPECTED_HASH "SHA256=${sha256}" TLS_VERIFY ON TIMEOUT 300)
      file(RENAME "${archive}.part" "${archive}")
    endif()
    file(SIZE "${archive}" actual_size)
    file(SHA256 "${archive}" actual_hash)
    if(NOT actual_size EQUAL size OR NOT actual_hash STREQUAL sha256)
      message(FATAL_ERROR "Drawing tool archive failed verification: ${archive}")
    endif()
    list(APPEND inputs "${archive}")
    string(TOUPPER "KIKI_DRAWING_${folder}" id)
    string(APPEND rc "${id} RCDATA \"${archive}\"\n")
    string(APPEND rows
      "    {\"${folder}\", L\"${id}\", \"${filename}\", ${size}, \"${sha256}\", \"${tree}\"},\n")
  endforeach()
  file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/PlayfieldPackages.h" CONTENT
"#pragma once
#include <cstdint>
namespace kiki::native::playfield_bundles::python {
struct Package {
    const char *folder;
    const wchar_t *resource;
    const char *filename;
    std::uint64_t size;
    const char *archiveHash;
    const char *treeHash;
};
inline constexpr Package packages[] = {
${rows}};
}
" @ONLY)
  set(KIKI_DRAWING_ARCHIVES "${directory}" PARENT_SCOPE)
  set(KIKI_DRAWING_RC "${rc}" PARENT_SCOPE)
  set(KIKI_DRAWING_INPUTS "${inputs}" PARENT_SCOPE)
endfunction()
