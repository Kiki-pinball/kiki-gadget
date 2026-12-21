set(KIKI_UPDATE_PUBLIC_KEY_FILE "" CACHE FILEPATH
  "Optional CNG RSA public-key blob overriding Kiki's bundled update key")
set(KIKI_DEFAULT_UPDATE_FEED
  ""
  CACHE STRING
  "Stable HTTPS signed-update feed embedded into Kiki release builds")

function(kiki_configure_publisher_key target)
  if(KIKI_UPDATE_PUBLIC_KEY_FILE)
    if(NOT EXISTS "${KIKI_UPDATE_PUBLIC_KEY_FILE}")
      message(FATAL_ERROR
        "KIKI_UPDATE_PUBLIC_KEY_FILE does not exist: ${KIKI_UPDATE_PUBLIC_KEY_FILE}")
    endif()
    file(READ "${KIKI_UPDATE_PUBLIC_KEY_FILE}" KIKI_UPDATE_PUBLIC_KEY_HEX HEX)
  else()
    file(READ
      "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/PublisherPublicKey.txt"
      KIKI_UPDATE_PUBLIC_KEY_HEX)
    string(REGEX REPLACE "[ \t\r\n]" "" KIKI_UPDATE_PUBLIC_KEY_HEX
      "${KIKI_UPDATE_PUBLIC_KEY_HEX}")
  endif()
  if(NOT KIKI_UPDATE_PUBLIC_KEY_HEX MATCHES "^[0-9a-fA-F]+$")
    message(FATAL_ERROR "The configured publisher public key is not hexadecimal")
  endif()
  string(LENGTH "${KIKI_UPDATE_PUBLIC_KEY_HEX}" key_hex_length)
  math(EXPR KIKI_UPDATE_PUBLIC_KEY_COUNT "${key_hex_length} / 2")
  math(EXPR key_hex_remainder "${key_hex_length} % 2")
  if(KIKI_UPDATE_PUBLIC_KEY_COUNT EQUAL 0 OR key_hex_remainder)
    message(FATAL_ERROR "The configured publisher public key is empty or truncated")
  endif()
  string(REGEX REPLACE "([0-9a-fA-F][0-9a-fA-F])" "0x\\1,"
    KIKI_UPDATE_PUBLIC_KEY_BYTES "${KIKI_UPDATE_PUBLIC_KEY_HEX}")
  if(KIKI_DEFAULT_UPDATE_FEED AND
     NOT KIKI_DEFAULT_UPDATE_FEED MATCHES "^https://")
    message(FATAL_ERROR "KIKI_DEFAULT_UPDATE_FEED must be an HTTPS URL")
  endif()
  set(KIKI_DEFAULT_UPDATE_FEED_ESCAPED "${KIKI_DEFAULT_UPDATE_FEED}")
  string(REPLACE "\\" "\\\\" KIKI_DEFAULT_UPDATE_FEED_ESCAPED
    "${KIKI_DEFAULT_UPDATE_FEED_ESCAPED}")
  string(REPLACE "\"" "\\\"" KIKI_DEFAULT_UPDATE_FEED_ESCAPED
    "${KIKI_DEFAULT_UPDATE_FEED_ESCAPED}")
  set(generated_directory "${CMAKE_CURRENT_BINARY_DIR}/generated/${target}")
  file(MAKE_DIRECTORY "${generated_directory}")
  configure_file(
    "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/PublisherKey.h.in"
    "${generated_directory}/PublisherKey.h" @ONLY)
  target_include_directories(${target} PRIVATE "${generated_directory}")
endfunction()
