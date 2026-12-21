# Unmodified LZMA SDK sources (public domain, Igor Pavlov), compiled into the
# application as the 7z decoder for backglass archives; no runtime DLL.
set(lzma_dir "${KIKI_GADGET_SOURCE_DIR}/third_party/lzma")
set(lzma_units
  7zAlloc 7zArcIn 7zBuf 7zBuf2 7zCrc 7zCrcOpt 7zDec 7zFile 7zStream
  Bcj2 Bra Bra86 BraIA64 CpuArch Delta Lzma2Dec LzmaDec Ppmd7 Ppmd7Dec)
set(lzma_sources)
foreach(unit IN LISTS lzma_units)
  list(APPEND lzma_sources "${lzma_dir}/${unit}.c")
endforeach()
add_library(kiki_lzma STATIC ${lzma_sources})
# The SDK's own 7zDec configuration: PPMd streams decode, encoders stay out.
target_compile_definitions(kiki_lzma PRIVATE Z7_PPMD_SUPPORT Z7_EXTRACT_ONLY)

set(KIKI_LZMA_RESOURCES "${CMAKE_CURRENT_BINARY_DIR}/LzmaLicense.rc")
file(CONFIGURE OUTPUT "${KIKI_LZMA_RESOURCES}" CONTENT
  "KIKI_LZMA_LICENSE RCDATA \"${lzma_dir}/lzma-sdk.txt\"\n" @ONLY)
set_property(SOURCE "${KIKI_LZMA_RESOURCES}" PROPERTY OBJECT_DEPENDS
  "${lzma_dir}/lzma-sdk.txt")
