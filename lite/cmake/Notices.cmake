# Build the offline viewer from the same source and toolkit used by this build.
function(lite_notice heading path)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
  file(READ "${path}" body)
  string(APPEND LITE_NOTICES "\n\n${heading}\n\n${body}")
  set(LITE_NOTICES "${LITE_NOTICES}" PARENT_SCOPE)
endfunction()

set(LITE_NOTICES "")
lite_notice("Kiki Gadget" "${CMAKE_CURRENT_SOURCE_DIR}/COPYING")
lite_notice("FLTK" "${fltk_SOURCE_DIR}/COPYING")
lite_notice("miniaudio" "${miniaudio_SOURCE_DIR}/LICENSE")
configure_file(cmake/Notices.h.in generated/Notices.h @ONLY)
