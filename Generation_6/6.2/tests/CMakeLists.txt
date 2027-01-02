# Builds the whole system for a PC, with pretend hardware, and tests it. See docs/TESTING.md.
cmake_minimum_required(VERSION 3.20)
project(CyborgOSTests C CXX)

set(CMAKE_CXX_STANDARD 20)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
set(LIBRARIES "$ENV{HOME}/Arduino/libraries" CACHE PATH "Folder with lvgl, ArduinoJson, JPEGDEC and PNGdec")
option(SANITIZE "Check for memory errors and undefined behaviour" ON)

# On the watch, the MP3 decoder comes with the ESP32 core. The PC version builds the same one from source.
include(FetchContent)
FetchContent_Declare(helix GIT_REPOSITORY https://github.com/chmorgan/esp-libhelix-mp3.git GIT_TAG v1.0.3 SOURCE_SUBDIR none)
FetchContent_MakeAvailable(helix)
set(HELIX ${helix_SOURCE_DIR}/libhelix-mp3)

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(MEDIA ${CMAKE_CURRENT_BINARY_DIR}/media)
include_directories(${ROOT} ${ROOT}/src/apps ${ROOT}/src/games/arcade ${ROOT}/tests/host/shim ${LIBRARIES}/lvgl ${LIBRARIES}/ArduinoJson/src
                    ${LIBRARIES}/JPEGDEC/src ${LIBRARIES}/PNGdec/src ${HELIX}/pub ${HELIX}/real)
add_compile_definitions(LV_CONF_INCLUDE_SIMPLE __LINUX__ NO_SIMD PNG_MAX_BUFFERED_PIXELS=16386
                        TEST_DATA="${ROOT}/tests/data" MEDIA_FOLDER="${MEDIA}")
if(SANITIZE)
  add_compile_options(-fsanitize=address,undefined)
  add_link_options(-fsanitize=address,undefined)
endif()

file(GLOB_RECURSE vendor CONFIGURE_DEPENDS ${LIBRARIES}/lvgl/src/*.c ${LIBRARIES}/PNGdec/src/*.c ${HELIX}/real/*.c)
file(GLOB_RECURSE bundled CONFIGURE_DEPENDS ${ROOT}/src/vendor/*.c)
add_library(vendor STATIC ${vendor} ${bundled} ${HELIX}/mp3dec.c ${HELIX}/mp3tabs.c ${LIBRARIES}/JPEGDEC/src/JPEGDEC.cpp ${LIBRARIES}/PNGdec/src/PNGdec.cpp)
target_compile_options(vendor PRIVATE -w -fno-sanitize=undefined)
file(GLOB helixSources ${HELIX}/*.c ${HELIX}/real/*.c)
set_source_files_properties(${helixSources} PROPERTIES COMPILE_OPTIONS "-include;${ROOT}/tests/host/shim/helix_generic.h")

file(GLOB_RECURSE system CONFIGURE_DEPENDS ${ROOT}/src/core/*.cpp ${ROOT}/src/services/*.cpp ${ROOT}/src/media/*.cpp ${ROOT}/src/maths/*.cpp
     ${ROOT}/src/graphics/*.cpp ${ROOT}/src/web/*.cpp ${ROOT}/src/mail/*.cpp ${ROOT}/src/pdf/*.cpp ${ROOT}/src/scripting/*.cpp ${ROOT}/src/games/*.cpp ${ROOT}/src/ui/*.cpp ${ROOT}/src/ui/fonts/*.c ${ROOT}/src/apps/*.cpp)
add_library(cyborg OBJECT ${system} ${ROOT}/src/hardware/ButtonRecognizer.cpp ${ROOT}/src/hardware/SleepSlice.cpp ${ROOT}/src/hardware/PixelRotation.cpp ${ROOT}/src/hardware/RadioAddress.cpp host/hardware/HostHardware.cpp)
target_compile_options(cyborg PRIVATE -Wall -Wextra -Wno-maybe-uninitialized $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti;-fno-sanitize=vptr>)

# Read by nearly every file.
target_precompile_headers(cyborg PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/host/Common.h>)

find_package(Threads REQUIRED)
foreach(suite unit ui)
  file(GLOB sources CONFIGURE_DEPENDS ${suite}/*.cpp)
  add_executable(${suite} ${sources})
  target_compile_options(${suite} PRIVATE -fno-rtti -fno-sanitize=vptr)
  target_precompile_headers(${suite} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/host/Common.h>)
  target_link_libraries(${suite} cyborg vendor Threads::Threads)
  target_link_options(${suite} PRIVATE -Wl,--wrap=gettimeofday,--wrap=settimeofday)
endforeach()

add_custom_command(OUTPUT ${MEDIA}/rotated.jpg COMMAND sh ${ROOT}/tests/data/make_media.sh ${MEDIA} DEPENDS data/make_media.sh data/make_pictures.py)
add_custom_target(media ALL DEPENDS ${MEDIA}/rotated.jpg)

enable_testing()
add_test(NAME unit COMMAND unit)
add_test(NAME ui COMMAND ui)
set_tests_properties(unit ui PROPERTIES RUN_SERIAL TRUE)
