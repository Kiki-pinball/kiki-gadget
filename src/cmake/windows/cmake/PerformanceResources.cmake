set(KIKI_PERFORMANCE_MODEL
  ${KIKI_GADGET_SOURCE_DIR}/modules/diagnostics/performance/PerformanceModel.cpp
  ${KIKI_GADGET_SOURCE_DIR}/modules/diagnostics/performance/PerformanceJson.cpp
  ${KIKI_GADGET_SOURCE_DIR}/modules/diagnostics/performance/PerformanceService.cpp)
set(KIKI_PERFORMANCE_WINDOWS
  ${KIKI_GADGET_SOURCE_DIR}/platform/windows/metrics/WindowsMetrics.cpp
  ${KIKI_GADGET_SOURCE_DIR}/platform/windows/metrics/MetricsCounters.cpp)
set(performance_web "${KIKI_GADGET_SOURCE_DIR}/modules/diagnostics/performance/web")
set(performance_resources "${CMAKE_CURRENT_BINARY_DIR}/Performance.rc")
file(CONFIGURE OUTPUT "${performance_resources}" CONTENT
  "#include <windows.h>\nKIKI_PERFORMANCE_HTML RCDATA \"${performance_web}/index.html\"\nKIKI_PERFORMANCE_JS RCDATA \"${performance_web}/performance.js\"\nKIKI_PERFORMANCE_CSS RCDATA \"${performance_web}/performance.css\"\n" @ONLY)
set_property(SOURCE "${performance_resources}" PROPERTY OBJECT_DEPENDS
  "${performance_web}/index.html;${performance_web}/performance.js;${performance_web}/performance.css")
