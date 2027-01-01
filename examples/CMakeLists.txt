# Builds the example sketches for the desktop with the help of the Arduino Emulator.
# The servers use port 8080: e.g. build/examples/serverPDF and http://localhost:8080
#
# Not supported is serverPostMP3, because it needs an AudioKit board.

set(TINYHTTP_EXAMPLE_PORT 8080 CACHE STRING "Port of the example servers on the desktop")

# Use a local copy with -DFETCHCONTENT_SOURCE_DIR_TINYPDF=... or ..._ARDUINOJSON=...
# Both are header only, so we just need the sources
FetchContent_Declare(tinypdf GIT_REPOSITORY "https://github.com/pschatzmann/TinyPDF.git" GIT_TAG main)
FetchContent_GetProperties(tinypdf)
if(NOT tinypdf_POPULATED)
  FetchContent_Populate(tinypdf)
endif()
FetchContent_Declare(arduinojson GIT_REPOSITORY "https://github.com/bblanchon/ArduinoJson.git" GIT_TAG v6.21.5 GIT_SHALLOW ON)
FetchContent_GetProperties(arduinojson)
if(NOT arduinojson_POPULATED)
  FetchContent_Populate(arduinojson)
endif()

foreach(example
    client server serverEthernet serverHttpForm serverLog serverMP3 serverPDF serverSD serverStream serverWithTask ticker webDAVClient webDAVClientSD webDAVServer webSocketClient webSocketServer
    webservice/webservice webservice/webservice-ext webservice/webservice-html
    webservice/webservice-html-dns webservice/webservice-html-tunnel
    zany_experiments/serverWebCopy zany_experiments/webCopy)
  get_filename_component(sketch ${example} NAME)
  arduino_sketch(example_${sketch} ${CMAKE_CURRENT_SOURCE_DIR}/${example}/${sketch}.ino
                 LIBRARIES tinyhttp_library
                 DEFINITIONS HTTP_PORT=${TINYHTTP_EXAMPLE_PORT})
  target_include_directories(example_${sketch} PRIVATE
                             ${tinypdf_SOURCE_DIR}/src ${arduinojson_SOURCE_DIR}/src)
  # the WebDAV clients use the webDAVServer example
  target_compile_definitions(example_${sketch} PRIVATE
                             WEBDAV_URL="http://127.0.0.1:${TINYHTTP_EXAMPLE_PORT}/dav")
  # like the Arduino IDE
  target_compile_options(example_${sketch} PRIVATE -include Arduino.h)
  # arduino_sketch() activates -Werror: optimized builds report an unused result in the
  # headers of the emulator, which must not stop our build
  target_compile_options(example_${sketch} PRIVATE -Wno-error=unused-result)
  set_target_properties(example_${sketch} PROPERTIES OUTPUT_NAME ${sketch})
endforeach()
