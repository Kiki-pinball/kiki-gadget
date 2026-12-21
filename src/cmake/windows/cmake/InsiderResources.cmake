find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(KIKI_IC_GENERATED "${CMAKE_CURRENT_BINARY_DIR}/insider")
set(KIKI_IC_DEFAULTS "${KIKI_GADGET_SOURCE_DIR}/app/resources/insider_artwork")
# A composing edition may select its own reviewed export of the same format.
if(NOT KIKI_IC_CATALOG)
  set(KIKI_IC_CATALOG "${KIKI_GADGET_SOURCE_DIR}/app/resources/achievement_library/catalog.json")
endif()
set(KIKI_SCORE_CATALOG "${KIKI_GADGET_SOURCE_DIR}/app/resources/game_logos/catalog.json")
if(KIKI_CARD_PROVIDER_DIR)
  include("${KIKI_CARD_PROVIDER_DIR}/Catalogs.cmake" OPTIONAL)
endif()
set(KIKI_IC_PREPARE "${KIKI_GADGET_ROOT}/tools/prepare_insider_catalog.py")
file(GLOB KIKI_IC_BADGES CONFIGURE_DEPENDS "${KIKI_IC_DEFAULTS}/badges/*.png")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${KIKI_IC_PREPARE}" "${KIKI_IC_CATALOG}" ${KIKI_IC_BADGES})
execute_process(
  COMMAND "${Python3_EXECUTABLE}" -B "${KIKI_IC_PREPARE}"
    "${KIKI_IC_CATALOG}" "${KIKI_IC_DEFAULTS}/badges" "${KIKI_IC_GENERATED}"
  COMMAND_ERROR_IS_FATAL ANY)
set(KIKI_ACHIEVEMENT_RESOURCES "${KIKI_IC_GENERATED}/AchievementSeeds.rc")
# windres doesn't track files referenced by RCDATA.
set_property(SOURCE "${KIKI_ACHIEVEMENT_RESOURCES}" PROPERTY OBJECT_DEPENDS
  "${KIKI_IC_PREPARE};${KIKI_IC_CATALOG};${KIKI_IC_BADGES}")

file(GLOB KIKI_IC_AVATARS CONFIGURE_DEPENDS "${KIKI_IC_DEFAULTS}/avatars/*.png")
set(KIKI_IC_AVATAR_RC "${KIKI_IC_GENERATED}/InsiderAvatars.rc")
set(KIKI_IC_AVATAR_CATALOG "${KIKI_IC_GENERATED}/InsiderAvatarCatalog.tsv")
add_custom_command(
  OUTPUT "${KIKI_IC_AVATAR_RC}" "${KIKI_IC_AVATAR_CATALOG}"
  COMMAND "${Python3_EXECUTABLE}" -B "${KIKI_GADGET_ROOT}/tools/embed_insider_avatars.py"
    --source "${KIKI_IC_DEFAULTS}/avatars"
    --resource-file "${KIKI_IC_AVATAR_RC}"
    --embedded-catalog "${KIKI_IC_AVATAR_CATALOG}"
  DEPENDS "${KIKI_GADGET_ROOT}/tools/embed_insider_avatars.py" ${KIKI_IC_AVATARS}
  COMMENT "Embedding Kiki's offline player avatars"
  VERBATIM)
set(KIKI_GADGET_INSIDER_AVATAR_RESOURCES "${KIKI_IC_AVATAR_RC}" "${KIKI_IC_AVATAR_CATALOG}")
