# Use the same repository version and Windows version fields in both editions.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${KIKI_GADGET_SOURCE_DIR}/../VERSION")
file(STRINGS "${KIKI_GADGET_SOURCE_DIR}/../VERSION" KIKI_GADGET_VERSION
  LIMIT_COUNT 1)
string(STRIP "${KIKI_GADGET_VERSION}" KIKI_GADGET_VERSION)
# A numeric core with an optional Semantic Versioning pre-release, such as
# 0.294 or 1.0.0-alpha1. Signed feeds carry it as release_version, which
# allows at most 32 characters, and the Gadget parses it with
# modules/updates/policy/ReleaseVersion.h.
string(LENGTH "${KIKI_GADGET_VERSION}" KIKI_GADGET_VERSION_LENGTH)
if(KIKI_GADGET_VERSION_LENGTH GREATER 32 OR NOT KIKI_GADGET_VERSION MATCHES
    "^([0-9]+(\\.[0-9]+)*)(-([0-9A-Za-z-]+(\\.[0-9A-Za-z-]+)*))?$")
  message(FATAL_ERROR "VERSION must be numeric components separated by dots, "
    "optionally followed by -<pre-release> (for example 1.0.0-alpha1)")
endif()
set(KIKI_GADGET_VERSION_CORE "${CMAKE_MATCH_1}")
set(KIKI_GADGET_VERSION_PRERELEASE "${CMAKE_MATCH_4}")
string(REPLACE "." ";" KIKI_GADGET_VERSION_IDENTIFIERS
  "${KIKI_GADGET_VERSION_PRERELEASE}")
foreach(KIKI_GADGET_VERSION_IDENTIFIER IN LISTS KIKI_GADGET_VERSION_IDENTIFIERS)
  if(KIKI_GADGET_VERSION_IDENTIFIER MATCHES "^0[0-9]+$")
    message(FATAL_ERROR
      "VERSION pre-release numbers must not have leading zeros")
  endif()
endforeach()
# The Windows file version holds only the numeric core.
string(REPLACE "." ";" KIKI_GADGET_VERSION_PARTS "${KIKI_GADGET_VERSION_CORE}")
list(LENGTH KIKI_GADGET_VERSION_PARTS KIKI_GADGET_VERSION_PART_COUNT)
if(KIKI_GADGET_VERSION_PART_COUNT GREATER 4)
  message(FATAL_ERROR "VERSION must contain at most four numeric components")
endif()
set(KIKI_GADGET_FILE_VERSION_PARTS)
foreach(KIKI_GADGET_VERSION_INDEX RANGE 0 3)
  set(KIKI_GADGET_VERSION_PART 0)
  if(KIKI_GADGET_VERSION_INDEX LESS KIKI_GADGET_VERSION_PART_COUNT)
    list(GET KIKI_GADGET_VERSION_PARTS ${KIKI_GADGET_VERSION_INDEX}
      KIKI_GADGET_VERSION_PART)
    # Each field of the Windows file version is 16 bits wide.
    string(LENGTH "${KIKI_GADGET_VERSION_PART}" KIKI_GADGET_VERSION_PART_LENGTH)
    if(KIKI_GADGET_VERSION_PART_LENGTH GREATER 5 OR
        KIKI_GADGET_VERSION_PART GREATER 65535)
      message(FATAL_ERROR "VERSION components must not exceed 65535")
    endif()
  endif()
  list(APPEND KIKI_GADGET_FILE_VERSION_PARTS
    "${KIKI_GADGET_VERSION_PART}")
endforeach()
list(JOIN KIKI_GADGET_FILE_VERSION_PARTS "," KIKI_GADGET_FILE_VERSION)
configure_file("${KIKI_GADGET_SOURCE_DIR}/app/resources/KikiVersion.h.in"
  "${CMAKE_CURRENT_BINARY_DIR}/KikiVersion.h" @ONLY)
# The version changes with every release. Sources that state it read it from
# this header (core/GadgetVersion.h), not from every compile command, so a
# compiler cache keeps serving all other sources across a version change.
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/KikiGadgetVersion.h"
  CONTENT "#pragma once\n#define KIKI_GADGET_VERSION \"@KIKI_GADGET_VERSION@\"\n" @ONLY)

# MinGW's resource compiler does not track nested includes on incremental builds.
set(KIKI_GADGET_VERSION_INPUTS
  "${CMAKE_CURRENT_BINARY_DIR}/KikiVersion.h"
  "${KIKI_GADGET_SOURCE_DIR}/resources/GadgetVersion.rcinc")
