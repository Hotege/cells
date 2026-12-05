cmake_minimum_required(VERSION 3.20)

project(Cells
    VERSION 1.0.0
    DESCRIPTION "Poisson-disk Voronoi area-claiming game"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(CELLS_BUILD_TESTS "Build the headless core test suite" ON)
option(CELLS_BUILD_WIN32_UI "Build the native Win32 UI (Windows only)" ON)
option(CELLS_BUILD_TOOLS "Build the CLI and SVG snapshot tools" ON)
option(CELLS_BUILD_MONTECARLO "Build the Monte Carlo simulation layer (needs std::thread)" ON)

# CDT is vendored as a header-only dependency. The source tree is kept intact
# under third_party/CDT so its MPL-2.0 license and provenance remain clear.
add_library(cdt INTERFACE)
target_include_directories(cdt INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/CDT/CDT/include)

add_library(cells_core STATIC
    src/geometry.cpp
    src/poisson.cpp
    src/board.cpp
    src/game.cpp)
add_library(cells::core ALIAS cells_core)
target_include_directories(cells_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(cells_core PRIVATE cdt)
target_compile_features(cells_core PUBLIC cxx_std_17)

if(MSVC)
    add_compile_options(/W4 /permissive-)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

if(CELLS_BUILD_TOOLS)
    add_executable(cells_cli apps/cells_cli.cpp)
    target_link_libraries(cells_cli PRIVATE cells_core)

    add_executable(cells_snapshot apps/cells_snapshot.cpp)
    target_link_libraries(cells_snapshot PRIVATE cells_core)
endif()

if(WIN32 AND CELLS_BUILD_WIN32_UI)
    add_executable(cells_win32 WIN32 apps/cells_win32.cpp)
    target_link_libraries(cells_win32 PRIVATE cells_core gdi32 user32 shell32)
endif()

if(CELLS_BUILD_TESTS)
    enable_testing()
    add_executable(cells_tests tests/test_core.cpp)
    target_link_libraries(cells_tests PRIVATE cells_core)
    add_test(NAME cells_core_tests COMMAND cells_tests)
endif()

# Monte Carlo layer: sits on top of the public core API. The core does not
# depend on it; the UIs use it for the computer opponent when it is built.
if(CELLS_BUILD_MONTECARLO)
    set(THREADS_PREFER_PTHREAD_FLAG ON)
    find_package(Threads REQUIRED)

    add_library(cells_mc STATIC
        src/mc/playout.cpp
        src/mc/policy.cpp
        src/mc/experiments.cpp
        src/mc/search.cpp)
    add_library(cells::mc ALIAS cells_mc)
    target_link_libraries(cells_mc PUBLIC cells_core Threads::Threads)

    if(CELLS_BUILD_TOOLS)
        add_executable(cells_sim apps/cells_sim.cpp)
        target_link_libraries(cells_sim PRIVATE cells_mc)
        # Computer opponent in the terminal UI.
        target_link_libraries(cells_cli PRIVATE cells_mc)
        target_compile_definitions(cells_cli PRIVATE CELLS_HAS_MONTECARLO)
    endif()

    if(TARGET cells_win32)
        # Computer opponent in the window.
        target_link_libraries(cells_win32 PRIVATE cells_mc)
        target_compile_definitions(cells_win32 PRIVATE CELLS_HAS_MONTECARLO)
    endif()

    if(CELLS_BUILD_TESTS)
        add_executable(cells_mc_tests tests/test_mc.cpp)
        target_link_libraries(cells_mc_tests PRIVATE cells_mc)
        add_test(NAME cells_mc_tests COMMAND cells_mc_tests)

        add_executable(cells_opponent_tests tests/test_opponent.cpp)
        target_include_directories(cells_opponent_tests PRIVATE apps)
        target_link_libraries(cells_opponent_tests PRIVATE cells_mc)
        add_test(NAME cells_opponent_tests COMMAND cells_opponent_tests)
    endif()
endif()
