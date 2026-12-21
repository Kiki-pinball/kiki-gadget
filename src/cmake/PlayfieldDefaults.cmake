# Only device data and reproduction instructions ship in either edition.
set(KIKI_PLAYFIELD_DEFAULT_DIR "${KIKI_GADGET_SOURCE_DIR}/app/resources/playfield_defaults")
file(GLOB KIKI_PLAYFIELD_DEFAULTS CONFIGURE_DEPENDS
  RELATIVE "${KIKI_PLAYFIELD_DEFAULT_DIR}"
  "${KIKI_PLAYFIELD_DEFAULT_DIR}/*/source.json"
  "${KIKI_PLAYFIELD_DEFAULT_DIR}/*/inventory.json"
  "${KIKI_PLAYFIELD_DEFAULT_DIR}/*/topper-presentation/topper-layout.json"
  "${KIKI_PLAYFIELD_DEFAULT_DIR}/*/layout.json")
