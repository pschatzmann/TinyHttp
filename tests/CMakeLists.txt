# Native unit tests: they run on the desktop with the help of the Arduino Emulator
#
#   cmake -S . -B build && cmake --build build -j
#   ctest --test-dir build -j4 --output-on-failure

# The tests use the Arduino API of the emulator and not our own replacements
# in src/Platform, which are activated by PLATFORM_LINUX
remove_definitions(-DPLATFORM_LINUX)

option(TINYHTTP_SANITIZE "Build the tests with the address and undefined behavior sanitizers" OFF)

# Each test is a separate program, because the library headers define global variables
foreach(name strings containers url protocol ticker client_server)
  add_executable(test_${name} test_${name}.cpp)
  target_link_libraries(test_${name} PRIVATE tinyhttp_library arduino_emulator)
  if(TINYHTTP_SANITIZE)
    target_compile_options(test_${name} PRIVATE -fsanitize=address,undefined -g)
    target_link_options(test_${name} PRIVATE -fsanitize=address,undefined)
  endif()
  add_test(NAME ${name} COMMAND test_${name})
  # prevent that a hanging connection blocks the test run
  set_tests_properties(${name} PROPERTIES TIMEOUT 60)
endforeach()
