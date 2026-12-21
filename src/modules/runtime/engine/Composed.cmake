# Applied in the owning directory so every Full and Lite consumer sees
# the same session type, including tools compiled outside the host bundle.
# The staged SDK root is the only engine input.
if(KIKI_HOST_BUILD_DIR AND NOT TARGET kiki_gadget_engine)
  include("${CMAKE_CURRENT_LIST_DIR}/Engine.cmake")
  if(NOT DEFINED expected_sdk_revision)
    set(expected_sdk_revision "$ENV{PROJECT_HOME}")
  endif()
  kiki_engine_target(kiki_gadget_engine kiki_runtime A32 "${KIKI_HOST_BUILD_DIR}")
  get_target_property(engine_includes kiki_gadget_engine INTERFACE_INCLUDE_DIRECTORIES)
  get_target_property(engine_defines kiki_gadget_engine COMPILE_DEFINITIONS)
  add_compile_definitions(KIKI_COMPOSED_HOST=1 ${engine_defines})
  include_directories(BEFORE ${engine_includes} "${KIKI_HOST_BUILD_DIR}/include")
  # Full registers the loader test; Lite shares the engine target only.
  if(BUILD_TESTING AND PROJECT_NAME STREQUAL "KikiGadget")
    include("${CMAKE_CURRENT_LIST_DIR}/Tests.cmake")
  endif()
endif()

# Every program and library of the owning directory links the one definition
# of the runtime build id and profile count (EngineBuild.h), once the directory
# has defined them all. Libraries name it too, so it follows them on a link line.
function(kiki_link_engine_build)
  get_property(targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
  foreach(target IN LISTS targets)
    get_target_property(type ${target} TYPE)
    if(type MATCHES "^(EXECUTABLE|STATIC_LIBRARY|SHARED_LIBRARY)$" AND
       NOT target MATCHES "^kiki_gadget_engine(_build)?$")
      target_link_libraries(${target} PRIVATE kiki_gadget_engine_build)
    endif()
  endforeach()
endfunction()
if(TARGET kiki_gadget_engine_build)
  cmake_language(DEFER CALL kiki_link_engine_build)
endif()
