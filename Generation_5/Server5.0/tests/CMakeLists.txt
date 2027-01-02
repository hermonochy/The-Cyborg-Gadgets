cmake_minimum_required(VERSION 3.20)
project(Server5Tests C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options(-g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer)
add_link_options(-fsanitize=address,undefined)

file(GLOB_RECURSE SERVER ${CMAKE_SOURCE_DIR}/../src/*.cpp)
list(FILTER SERVER EXCLUDE REGEX "/src/hardware/|core/Platform.cpp|core/Retained.cpp")
set(CLIENT ${CMAKE_SOURCE_DIR}/../client/CyborgServerClient/src/ServerClient.cpp ${CMAKE_SOURCE_DIR}/../client/CyborgServerClient/src/RemoteFile.cpp
    ${CMAKE_SOURCE_DIR}/../client/CyborgServerClient/src/MediaStream.cpp)
file(GLOB TESTS ${CMAKE_SOURCE_DIR}/unit/*.cpp)

# The FAT library of the Arduino core.
add_library(fat STATIC fat/ff.c fat/ffunicode.c)
target_include_directories(fat PUBLIC fat host/include)
target_compile_options(fat PRIVATE  -fno-sanitize=undefined -w)

add_executable(tests main.cpp Bench.cpp host/HostHardware.cpp ${SERVER} ${CLIENT} ${TESTS})
target_link_libraries(tests fat)
target_compile_options(tests PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
