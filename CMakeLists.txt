# Works with 3.11 and tested through 3.19
cmake_minimum_required(VERSION 3.11...3.19)

# Project name and a few useful settings. Other commands can pick up the results
project(
  TinyHttp
  VERSION 0.4.1
  DESCRIPTION "TinyHttp (Arduino) Library"
  LANGUAGES CXX)

  include(FetchContent)

  # Build with Linux Arduino Emulator
  FetchContent_Declare(arduino_emulator GIT_REPOSITORY "https://github.com/pschatzmann/Arduino-Emulator.git" GIT_TAG main )
  FetchContent_GetProperties(arduino_emulator)
  if(NOT arduino_emulator_POPULATED)
      FetchContent_Populate(arduino_emulator)
      add_subdirectory(${arduino_emulator_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/emulator)
  endif()

  # The compiled library code is here
  add_subdirectory(src)


# Examples and tests are only built if this is the main project: deactivate with
# -DTINYHTTP_BUILD_EXAMPLES=OFF and -DBUILD_TESTING=OFF
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
  option(TINYHTTP_BUILD_EXAMPLES "Build the example sketches for the desktop" ON)
  if(TINYHTTP_BUILD_EXAMPLES)
    add_subdirectory(examples)
  endif()
  include(CTest)
  if(BUILD_TESTING)
    add_subdirectory(tests)
  endif()
endif()
