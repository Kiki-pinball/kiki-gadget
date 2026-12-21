include("${CMAKE_CURRENT_LIST_DIR}/PerformanceResources.cmake")
target_sources(Kiki PRIVATE
  ${KIKI_PERFORMANCE_MODEL} ${KIKI_PERFORMANCE_WINDOWS}
  ${KIKI_GADGET_SOURCE_DIR}/platform/windows/metrics/MetricsHttp.cpp
  ${KIKI_GADGET_SOURCE_DIR}/platform/windows/metrics/MetricsWorker.cpp
  ${KIKI_GADGET_SOURCE_DIR}/modules/diagnostics/performance/PerformanceWindow.cpp
  "${performance_resources}")
target_link_libraries(Kiki PRIVATE pdh psapi dxgi)
if(BUILD_TESTING)
  add_test(NAME kiki_performance_worker
    COMMAND "${Python3_EXECUTABLE}"
    "${KIKI_GADGET_SOURCE_DIR}/modules/diagnostics/performance/PerformanceWorkerTest.py"
    "$<TARGET_FILE:Kiki>")
  set_tests_properties(kiki_performance_worker PROPERTIES TIMEOUT 65)
  add_executable(kiki_performance_test
    ${KIKI_GADGET_SOURCE_DIR}/modules/diagnostics/performance/PerformanceTest.cpp
    ${KIKI_PERFORMANCE_MODEL} ${KIKI_JSON_OBJECTS})
  target_include_directories(kiki_performance_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
  target_compile_features(kiki_performance_test PRIVATE cxx_std_17)
  target_compile_options(kiki_performance_test PRIVATE -Wall -Wextra -Wpedantic)
  target_link_options(kiki_performance_test PRIVATE -static -static-libgcc -static-libstdc++)
  add_test(NAME kiki_performance COMMAND kiki_performance_test)
  add_executable(kiki_performance_windows_test
    ${KIKI_GADGET_SOURCE_DIR}/platform/windows/metrics/WindowsMetricsTest.cpp
    ${KIKI_PERFORMANCE_WINDOWS} ${KIKI_PERFORMANCE_MODEL} ${KIKI_JSON_OBJECTS})
  target_include_directories(kiki_performance_windows_test PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
  target_compile_features(kiki_performance_windows_test PRIVATE cxx_std_17)
  target_compile_options(kiki_performance_windows_test PRIVATE -Wall -Wextra -Wpedantic)
  target_link_options(kiki_performance_windows_test PRIVATE -static -static-libgcc -static-libstdc++)
  target_link_libraries(kiki_performance_windows_test PRIVATE pdh psapi dxgi)
  add_test(NAME kiki_performance_windows COMMAND kiki_performance_windows_test)
endif()
