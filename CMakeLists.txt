cmake_minimum_required(VERSION 3.21)

project(kiki_gadget C CXX RC)

if(NOT WIN32)
  message(FATAL_ERROR
    "kiki-gadget currently ships its dependency-minimal Windows application only")
endif()
if(NOT MINGW)
  message(FATAL_ERROR
    "kiki-gadget's definitive Windows build uses MSYS2 UCRT64 MinGW")
endif()

# One ordinary root build creates the application and all Gadget-owned tests.
enable_testing()

# Build identity and every compile-time resource come from this repository.
# The executable late-loads the separately installed Kiki runtime ABI; it does
# not fetch, configure, build, or package the Kiki source tree.
set(KIKI_GADGET_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
add_subdirectory(src/cmake/windows "${CMAKE_BINARY_DIR}/desktop")
