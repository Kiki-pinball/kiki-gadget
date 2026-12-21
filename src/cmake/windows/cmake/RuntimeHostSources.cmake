set(session_sources
  ../../modules/runtime/host/SystemSession.cpp
  ../../modules/runtime/host/SystemSessionNative.cpp)
if(KIKI_HOST_BUILD_DIR)
  set(session_sources ../../modules/runtime/engine/Engine.cpp)
endif()
kiki_source_bundle(kiki_runtime_host
  ${session_sources}
  ../../modules/runtime/host/RuntimeHost.cpp
  ../../modules/runtime/host/RuntimeApiSupport.cpp
  ../../modules/runtime/host/RuntimeHostFormatting.cpp
  ../../modules/runtime/host/RuntimePathSupport.cpp
  ../../modules/runtime/host/RuntimeStateStorage.cpp
  ../../modules/runtime/host/RuntimeSaveUpgrade.cpp
  ../../modules/runtime/host/RuntimeStateIdentity.cpp
  ../../modules/runtime/host/RuntimeInsiderAvatars.cpp
  ../../modules/runtime/host/RuntimeGameDataReferences.cpp
  ../../modules/runtime/host/RuntimeDebugEnvironment.cpp
  ../../modules/runtime/host/RuntimeRunEvidence.cpp
  ../../modules/runtime/host/RuntimeRunDiagnostics.cpp
  ../../modules/runtime/host/RuntimeProbe.cpp
  ../../modules/runtime/host/RuntimeAudio.cpp
  ../../modules/runtime/host/RuntimeHostLifecycle.cpp
  "${KIKI_GADGET_START_SYSTEM_SOURCE}"
  ../../modules/runtime/host/RuntimeSwitchStates.cpp
  ../../modules/runtime/host/RuntimeOutputHistory.cpp
  ../../modules/runtime/host/RuntimeOutputAcquisition.cpp
  ../../modules/runtime/host/RuntimeDiagnostics.cpp
  ../../modules/runtime/host/RuntimeDisplay.cpp
  ../../modules/runtime/host/RuntimeGuestSystem.cpp
  ../../modules/runtime/host/RuntimeCheckpoints.cpp)
target_include_directories(kiki_runtime_host PRIVATE "${KIKI_GADGET_SOURCE_DIR}")
set(KIKI_RUNTIME_HOST_OBJECTS
  $<TARGET_OBJECTS:kiki_runtime_host>
  ${KIKI_JSON_OBJECTS}
  ${KIKI_CHECKPOINT_NAME_OBJECTS}
  ${KIKI_PLATFORM_SUPPORT_OBJECTS}
  ${KIKI_ROM_LAUNCH_OBJECTS}
  ${KIKI_RUNTIME_INSTALLATION_OBJECTS}
  # A Spike 2 ROM set's game_sha256 covers its game member only, and its new
  # state is seeded from its root/ members. Bundles defined later in
  # SourceBundles.cmake resolve at generation time.
  $<TARGET_OBJECTS:kiki_rom_set>
  $<TARGET_OBJECTS:kiki_zip>
  $<TARGET_OBJECTS:kiki_case_guidance>
  # The lifecycle derives each debug run directory through the shared
  # log-location conventions. This file is also in the log-diagnostic
  # bundle, so it stays a source: a target linking both compiles one
  # copy instead of linking two.
  ../../modules/diagnostics/logs/LogLocations.cpp)
