# Native tests: they run on the desktop with the help of the Arduino Emulator
#
#   cmake -S . -B build && cmake --build build -j
#   ctest --test-dir build -j4 --output-on-failure

option(TINYHTTP_SANITIZE "Build the tests with the address and undefined behavior sanitizers" ON)

# Each file is a separate program
foreach(name strings containers url protocol ticker memory client_server extensions network websocket webdav_client performance)
  add_executable(test_${name} test_${name}.cpp)
  target_link_libraries(test_${name} PRIVATE tinyhttp_library arduino_emulator)
  if(name STREQUAL performance)
    target_compile_options(test_${name} PRIVATE -O2)
  elseif(TINYHTTP_SANITIZE)
    target_compile_options(test_${name} PRIVATE -g -fsanitize=address,undefined
                           -fno-sanitize-recover=undefined)
    target_link_options(test_${name} PRIVATE -fsanitize=address,undefined)
  endif()
  add_test(NAME ${name} COMMAND test_${name})
  set_tests_properties(${name} PROPERTIES TIMEOUT 120)
endforeach()
# the library must be usable from several files of a program
target_sources(test_client_server PRIVATE second_file.cpp)

# no other tests at the same time, because we measure the time
set_tests_properties(performance PROPERTIES RUN_SERIAL ON)

# Syntax checks (w/o https, because this is much faster): they are executed as tests, so that an error does not stop the build
set(emulator_includes $<TARGET_PROPERTY:arduino_emulator,INTERFACE_INCLUDE_DIRECTORIES>)
function(add_compile_test name file)
  add_test(NAME ${name}
           COMMAND ${CMAKE_CXX_COMPILER} -std=c++17 -fsyntax-only -w -DHOST
                   "-I$<JOIN:${emulator_includes},;-I>"
                   -I${PROJECT_SOURCE_DIR}/src -include Arduino.h ${ARGN} -x c++ ${file}
           COMMAND_EXPAND_LISTS)
endfunction()

# Each header must be usable without including other library headers first
file(GLOB_RECURSE headers RELATIVE ${PROJECT_SOURCE_DIR}/src CONFIGURE_DEPENDS
     ${PROJECT_SOURCE_DIR}/src/*.h)
# Excluded: headers for other platforms
list(FILTER headers EXCLUDE REGEX "ExtensionESPTask")
foreach(header ${headers})
  add_compile_test(header/${header} ${PROJECT_SOURCE_DIR}/src/${header})
endforeach()
# The library must be usable without any WiFi
foreach(header TinyHttp.h TinyHttp/HttpRequest.h TinyHttp/HttpWebSocketClient.h TinyHttp/HttpWebDAVClient.h TinyHttp/HttpExtensions.h)
  add_compile_test(no_wifi/${header} ${PROJECT_SOURCE_DIR}/src/${header} -DTINYHTTP_NO_WIFI)
endforeach()
add_compile_test(no_using_namespace ${CMAKE_CURRENT_SOURCE_DIR}/no_using_namespace.cpp)
