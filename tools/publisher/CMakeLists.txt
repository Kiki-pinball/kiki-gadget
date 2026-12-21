cmake_minimum_required(VERSION 3.24)
# The update feed signer on its own: the same sources as the application build's
# kiki_update_publisher target, with no SDK, engine, application or service
# configuration. The release workflow builds it in a job without secrets, so
# nothing else in the release build can influence the program that later holds
# the signing key. tools/tests/test_publisher_sources.py keeps both lists equal.
project(KikiUpdatePublisher LANGUAGES CXX)

if(NOT WIN32 OR NOT MINGW)
  message(FATAL_ERROR "The publisher uses Windows CNG and builds with MSYS2 UCRT64")
endif()
get_filename_component(src "${CMAKE_CURRENT_SOURCE_DIR}/../../src" ABSOLUTE)
# The signed-update code reads only the host ABI from the SDK's generated catalog
# (for runtime components, which public feeds never carry). The caller passes the
# value Kiki's generator emits (tools/release.py host-abi) instead of a whole SDK.
set(KIKI_HOST_ABI "" CACHE STRING "Host ABI emitted by Kiki's catalog generator")
if(NOT KIKI_HOST_ABI MATCHES "^[1-9][0-9]*$")
  message(FATAL_ERROR "Pass -DKIKI_HOST_ABI=<host ABI from Kiki's generate_catalog.py>")
endif()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/kiki_host_catalog.h"
  "#pragma once\n#define KIKI_HOST_ABI ${KIKI_HOST_ABI}u\n")

add_executable(kiki_update_publisher
  "${src}/modules/updates/publisher/PublisherCommand.cpp"
  "${src}/modules/updates/publisher/PublisherCrypto.cpp"
  "${src}/modules/updates/publisher/PublisherEncoding.cpp"
  "${src}/modules/updates/publisher/PublisherFileIO.cpp"
  "${src}/modules/updates/publisher/PublisherOptions.cpp"
  "${src}/modules/updates/publisher/PublisherPayload.cpp"
  "${src}/core/PublicEdition.cpp"
  "${src}/core/SignedUpdateHashing.cpp"
  "${src}/core/SignedUpdateLinks.cpp"
  "${src}/core/SignedUpdatePayload.cpp"
  "${src}/core/SignedUpdateSupport.cpp"
  "${src}/core/SignedUpdateVerification.cpp"
  "${src}/core/JsonEncoding.cpp"
  "${src}/core/JsonParser.cpp"
  "${src}/core/JsonStringParsing.cpp"
  "${src}/core/JsonValue.cpp")
set_target_properties(kiki_update_publisher PROPERTIES OUTPUT_NAME KikiUpdatePublisher)
target_include_directories(kiki_update_publisher PRIVATE "${src}" "${CMAKE_CURRENT_BINARY_DIR}/generated")
# The public edition's engine identity, as Engine.cmake sets it from the public SDK.
target_compile_definitions(kiki_update_publisher PRIVATE KIKI_ENGINE_NAME="kiki_runtime" KIKI_ENGINE_FRONTENDS="A32")
target_compile_features(kiki_update_publisher PRIVATE cxx_std_17)
target_compile_options(kiki_update_publisher PRIVATE -Wall -Wextra -Wpedantic)
target_link_options(kiki_update_publisher PRIVATE -municode -static -static-libgcc -static-libstdc++)
target_link_libraries(kiki_update_publisher PRIVATE bcrypt winhttp)
add_custom_command(TARGET kiki_update_publisher POST_BUILD
  COMMAND "${CMAKE_COMMAND}" "-DOBJDUMP=${CMAKE_OBJDUMP}" "-DEXECUTABLE=$<TARGET_FILE:kiki_update_publisher>"
    -P "${src}/cmake/VerifyWindowsSystemImports.cmake"
  VERBATIM)
