##
## Host unit tests of the VIGO NDIR signal processing (src/ndir_processing.*),
## on synthetic detector signals. Not part of the board build.
##
##   cmake -S apps-tools/vigo_ndir/tests -B build/vigo_ndir_tests
##   cmake --build build/vigo_ndir_tests && ctest --test-dir build/vigo_ndir_tests
##
## Offline builds can point FETCHCONTENT_SOURCE_DIR_GOOGLETEST to a local googletest checkout.
##
cmake_minimum_required(VERSION 3.14)
project(vigo_ndir_tests CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

enable_testing()

find_package(GTest QUIET)
if(NOT TARGET GTest::gtest_main)
    message(STATUS "System GTest not found - fetching GoogleTest via FetchContent")
    include(FetchContent)
    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG        v1.14.0
        GIT_SHALLOW    TRUE
    )
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()

add_executable(ndir_tests
    ../src/ndir_processing.cpp
    test_processing.cpp)
target_include_directories(ndir_tests PRIVATE ../src)
target_link_libraries(ndir_tests PRIVATE GTest::gtest_main pthread)
target_compile_options(ndir_tests PRIVATE -Wall -Wextra -Werror)

include(GoogleTest)
gtest_discover_tests(ndir_tests PROPERTIES LABELS vigo_ndir TIMEOUT 120)
