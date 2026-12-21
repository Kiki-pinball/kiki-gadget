# Use the exact tested package as a build input. Leave both options empty
# for the standalone development build with a manual first-install picker.
set(KIKI_LITE_PACKAGE "" CACHE FILEPATH "Windows plugin ZIP or POSIX plugin tar.gz")
set(KIKI_LITE_PACKAGE_SHA256 "" CACHE STRING "Expected SHA-256 of the tested package")
if(NOT KIKI_LITE_PACKAGE AND NOT KIKI_LITE_PACKAGE_SHA256)
  return()
endif()
if(NOT KIKI_LITE_PACKAGE OR NOT KIKI_LITE_PACKAGE_SHA256)
  message(FATAL_ERROR "Provide both KIKI_LITE_PACKAGE and KIKI_LITE_PACKAGE_SHA256")
endif()
file(REAL_PATH "${KIKI_LITE_PACKAGE}" bundle)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${bundle}")
file(SIZE "${bundle}" bytes)
file(SHA256 "${bundle}" sha256)
string(TOLOWER "${KIKI_LITE_PACKAGE_SHA256}" expected)
if(NOT sha256 STREQUAL expected OR bytes LESS 1 OR bytes GREATER 268435456)
  message(FATAL_ERROR "Invalid Lite package size or SHA-256")
endif()
if((WIN32 AND NOT bundle MATCHES "[.]zip$") OR (NOT WIN32 AND NOT bundle MATCHES "[.]tar[.]gz$"))
  message(FATAL_ERROR "Expected a .zip on Windows or a .tar.gz on POSIX")
endif()

# Let the assembler include the compressed bytes directly. No enormous
# generated C++ initializer, runtime dependency or persistent sidecar.
set(CMAKE_ASM_COMPILER "${CMAKE_C_COMPILER}")
enable_language(ASM)
configure_file(cmake/Bundle.S.in generated/Bundle.S @ONLY)
set(assembly "${CMAKE_CURRENT_BINARY_DIR}/generated/Bundle.S")
set_property(SOURCE "${assembly}" APPEND PROPERTY OBJECT_DEPENDS "${bundle}")
target_sources(lite_workflow PRIVATE "${assembly}")
set_property(SOURCE src/Bundle.cpp APPEND PROPERTY COMPILE_DEFINITIONS
  "LITE_BUNDLE_SIZE=${bytes}" "LITE_BUNDLE_SHA256=\"${sha256}\"")
message(STATUS "Lite embedded package: ${bytes} bytes, SHA-256 ${sha256}")
