cmake_minimum_required(VERSION 3.22.1)

# Native part of the Android app: the game libraries of the repository root,
# unchanged, plus a thin JNI bridge. It also builds on a desktop with a JDK,
# which is how android/hosttest/run.sh tests it without a device.
project(cells_android LANGUAGES CXX)

get_filename_component(CELLS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../.." ABSOLUTE)

if(NOT EXISTS "${CELLS_ROOT}/third_party/CDT/CDT/include/CDT.h")
    message(FATAL_ERROR "third_party/CDT is empty; run: git submodule update --init")
endif()

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# The move search is the expensive part, so optimise in debug builds of the app
# as well. No fused multiply-add contraction: the geometry code should round the
# same way on every ABI.
add_compile_options(-O3 -ffp-contract=off)

set(CELLS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(CELLS_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(CELLS_BUILD_WIN32_UI OFF CACHE BOOL "" FORCE)
set(CELLS_BUILD_MONTECARLO ON CACHE BOOL "" FORCE)
add_subdirectory("${CELLS_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/cells" EXCLUDE_FROM_ALL)

add_library(cells_android SHARED jni_bridge.cpp)
target_include_directories(cells_android PRIVATE "${CELLS_ROOT}/apps")
target_link_libraries(cells_android PRIVATE cells_mc)
target_compile_options(cells_android PRIVATE -Wall -Wextra -Wpedantic)

if(NOT ANDROID)
    find_package(JNI REQUIRED)
    target_include_directories(cells_android PRIVATE ${JNI_INCLUDE_DIRS})
endif()
