if(NOT DEFINED OBJDUMP OR NOT DEFINED EXECUTABLE)
  message(FATAL_ERROR "OBJDUMP and EXECUTABLE are required")
endif()
if(NOT EXISTS "${EXECUTABLE}")
  message(FATAL_ERROR "Kiki executable does not exist: ${EXECUTABLE}")
endif()

execute_process(
  COMMAND "${OBJDUMP}" -p "${EXECUTABLE}"
  RESULT_VARIABLE result
  OUTPUT_VARIABLE headers
  ERROR_VARIABLE error)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "Could not inspect Kiki imports: ${error}")
endif()

string(REGEX MATCHALL "DLL Name: [^\r\n]+" import_lines "${headers}")
if(NOT import_lines)
  message(FATAL_ERROR "Kiki import table was empty")
endif()

set(allowed_system_dlls
  ADVAPI32.DLL
  AVRT.DLL
  BCRYPT.DLL
  COMCTL32.DLL
  COMDLG32.DLL
  CRYPT32.DLL
  D2D1.DLL
  D3D11.DLL
  DWRITE.DLL
  DWMAPI.DLL
  DXGI.DLL
  GDI32.DLL
  GDIPLUS.DLL
  IMM32.DLL
  KERNEL32.DLL
  MF.DLL
  MFPLAT.DLL
  MFREADWRITE.DLL
  MMDEVAPI.DLL
  OLE32.DLL
  OLEAUT32.DLL
  PDH.DLL # Windows performance counters for the isolated metrics worker.
  PSAPI.DLL # Windows process memory metrics (older SDK import spelling).
  PROPSYS.DLL
  SETUPAPI.DLL
  SHELL32.DLL
  SHLWAPI.DLL
  USER32.DLL
  UXTHEME.DLL
  VERSION.DLL
  WINHTTP.DLL
  WS2_32.DLL)

foreach(import_line IN LISTS import_lines)
  string(REGEX REPLACE "^DLL Name: " "" imported_dll "${import_line}")
  string(STRIP "${imported_dll}" imported_dll)
  string(TOUPPER "${imported_dll}" imported_dll_upper)
  if(imported_dll_upper MATCHES "^(API|EXT)-MS-WIN-")
    continue()
  endif()
  list(FIND allowed_system_dlls "${imported_dll_upper}" allowed_index)
  if(allowed_index EQUAL -1)
    message(FATAL_ERROR
      "Kiki acquired a non-system DLL dependency: ${imported_dll}")
  endif()
endforeach()

message(STATUS "Kiki imports only Windows system DLLs")
