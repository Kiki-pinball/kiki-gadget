# Bind to the generated host contracts without importing the DLL at process start.
# root is the staged SDK root. The SDK carries its own check, the one every Kiki
# host and release tool runs; this host names only the runtime library and the
# CPU selections it takes. Candidates pass the approved Kiki commit as
# expected_sdk_revision.
# The SDK must not decide its own validity: before the check runs, its bytes
# (without CRs) must equal the trusted checker, either the approved Kiki
# checkout's runtime/cmake/KikiSdk.cmake given as KIKI_TRUSTED_SDK_CHECK or the
# digest pinned in KikiSdk.sha256 next to this file.
function(kiki_engine_target target expected frontends root)
  set(sdk_check "${root}/cmake/KikiSdk.cmake")
  if(NOT EXISTS "${sdk_check}")
    message(FATAL_ERROR "KIKI_HOST_BUILD_DIR is not a staged Kiki SDK: ${root}")
  endif()
  file(READ "${sdk_check}" text)
  string(REPLACE "\r" "" text "${text}")
  string(SHA256 found "${text}")
  if(KIKI_TRUSTED_SDK_CHECK)
    file(READ "${KIKI_TRUSTED_SDK_CHECK}" text)
    string(REPLACE "\r" "" text "${text}")
    string(SHA256 trusted "${text}")
  else()
    file(STRINGS "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/KikiSdk.sha256" trusted LIMIT_COUNT 1 REGEX "^[0-9a-f]+$")
  endif()
  if(NOT found STREQUAL trusted)
    message(FATAL_ERROR "The SDK's check differs from the trusted Kiki SDK check: ${sdk_check}")
  endif()
  include("${sdk_check}")
  kiki_sdk_check("${root}" "${expected}" "${frontends}" "${expected_sdk_revision}")
  set(sdk "${root}/generated")
  set(library "${KIKI_SDK_LIBRARY}")
  set(digest "${KIKI_SDK_BUILD_ID}")
  set(frontend "${KIKI_SDK_FRONTENDS}")
  set(profiles "${KIKI_SDK_PROFILES}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${sdk}/kiki_host_catalog.h")
  file(STRINGS "${sdk}/kiki_host_catalog.h" declarations REGEX "^KIKI_HOST_API int32_t KIKI_HOST_CALL kiki_host_")
  # Every edition exports the same kiki_host_ functions; the identity check at
  # load time tells the editions apart.
  set(functions "")
  foreach(line IN LISTS declarations)
    if(NOT line MATCHES "KIKI_HOST_CALL kiki_host_([a-z0-9_]+)[(]")
      message(FATAL_ERROR "Unexpected host declaration")
    endif()
    string(APPEND functions "HOST_CALL(${CMAKE_MATCH_1}, \"kiki_host_${CMAKE_MATCH_1}\")\n")
  endforeach()
  set(out "${CMAKE_CURRENT_BINARY_DIR}/${target}-bindings")
  file(GENERATE OUTPUT "${out}/HostFunctions.inc" CONTENT "${functions}")
  if(NOT TARGET ${target})
    add_library(${target} STATIC "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/Engine.cpp")
  endif()
  target_compile_features(${target} PUBLIC cxx_std_17)
  target_include_directories(${target} PUBLIC "${CMAKE_CURRENT_FUNCTION_LIST_DIR}" "${sdk}" "${out}")
  # The build id and the profile count change with runtime builds. They are not
  # in a header or on the compile commands but in this one source (declared in
  # EngineBuild.h), so a new runtime recompiles only it and relinks, and a
  # compiler cache keeps serving all other sources. Every program that uses them
  # links ${target}_build; one that does not fails to link.
  set(definitions "#include \"EngineBuild.h\"\n\nconst char kiki::engine::buildId[] = \"${digest}\";\n")
  string(APPEND definitions "const std::uint32_t kiki::engine::buildProfiles = ${profiles};\n")
  file(CONFIGURE OUTPUT "${out}/KikiEngineBuild.cpp" CONTENT "${definitions}" @ONLY)
  if(NOT TARGET ${target}_build)
    add_library(${target}_build STATIC "${out}/KikiEngineBuild.cpp")
    target_include_directories(${target}_build PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  endif()
  target_compile_definitions(${target} PRIVATE KIKI_ENGINE_NAME="${library}"
    KIKI_ENGINE_FILE="${library}${CMAKE_SHARED_LIBRARY_SUFFIX}" KIKI_ENGINE_FRONTENDS="${frontend}")
  target_link_libraries(${target} PUBLIC ${target}_build PRIVATE ${CMAKE_DL_LIBS})
endfunction()
