# This is a header only library

add_library(tinyhttp_library INTERFACE)

# We need this directory, and users of our library will need it too
target_include_directories(tinyhttp_library INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

# The library uses the Arduino API
target_link_libraries(tinyhttp_library INTERFACE arduino_emulator)

# All users of this library will need at least C++11
target_compile_features(tinyhttp_library INTERFACE cxx_std_11)

# The emulator only lists the content of SD directories if this is defined
target_compile_definitions(tinyhttp_library INTERFACE USE_FILESYSTEM)
