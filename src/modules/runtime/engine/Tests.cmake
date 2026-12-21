# The engine loader against the SDK's runtime. Qualification checks run
# the same executable against substituted runtimes with --reject.
add_executable(engine_test "${CMAKE_CURRENT_LIST_DIR}/EngineTest.cpp")
target_link_libraries(engine_test PRIVATE kiki_gadget_engine)
target_compile_options(engine_test PRIVATE -UNDEBUG)
file(STRINGS "${KIKI_HOST_BUILD_DIR}/generated/identity.txt" engine_identity)
list(GET engine_identity 0 engine_library)
list(GET engine_identity 3 engine_profiles)
add_test(NAME engine_contract COMMAND engine_test
  "${KIKI_HOST_BUILD_DIR}/${engine_library}${CMAKE_SHARED_LIBRARY_SUFFIX}" "${engine_profiles}")
