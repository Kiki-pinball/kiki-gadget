set(album "${CMAKE_CURRENT_LIST_DIR}/Album.jpg")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${album}")
file(READ "${album}" pixels HEX)
string(REGEX REPLACE "(..)" "0x\\1," pixels "${pixels}")
string(REPEAT "0x..," 16 row)
string(REGEX REPLACE "(${row})" "\\1\n" pixels "${pixels}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/AlbumData.h"
  CONTENT "inline unsigned char albumJpeg[] = {@pixels@};\n" @ONLY)
unset(pixels)
