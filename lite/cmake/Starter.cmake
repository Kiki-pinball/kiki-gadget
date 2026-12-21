# Keep the executable self-contained. The VPX is a small original table and the
# companion script is bound to the selected Kiki profile at import time.
set(starter_dir "${CMAKE_CURRENT_SOURCE_DIR}/starter")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${starter_dir}/ScoreView.vpx.in" "${starter_dir}/ScoreView.vbs.in" "${starter_dir}/ScoreView.scv.in")
file(READ "${starter_dir}/ScoreView.vpx.in" VPX_BYTES HEX)
string(REGEX REPLACE "(..)" "0x\\1," VPX_BYTES "${VPX_BYTES}")
string(REPEAT "0x..," 16 line)
string(REGEX REPLACE "(${line})" "\\1\n" VPX_BYTES "${VPX_BYTES}")
file(READ "${starter_dir}/ScoreView.vbs.in" VBS_CONTENT)
file(READ "${starter_dir}/ScoreView.scv.in" SCV_CONTENT)
configure_file(cmake/Starter.h.in generated/Starter.h @ONLY)
