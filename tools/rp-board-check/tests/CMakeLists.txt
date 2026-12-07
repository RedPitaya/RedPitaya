##
## Unit tests of rp-board-check on the build host, on a board as a directory tree.
## Offline builds can point FETCHCONTENT_SOURCE_DIR_GOOGLETEST to a local googletest checkout.
##
set(RP_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../..)

# only the library targets of api-cli, not its own tests
set(RP_CLI_SAVED_TESTS ${BUILD_UNIT_TESTS})
set(BUILD_UNIT_TESTS OFF)
add_subdirectory(${RP_ROOT}/rp-api/api-cli ${CMAKE_BINARY_DIR}/rp-cli EXCLUDE_FROM_ALL)
set(BUILD_UNIT_TESTS ${RP_CLI_SAVED_TESTS})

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

add_executable(rp_board_check_tests
    ../src/check_spec.cpp
    ../src/check_body.cpp
    test_check.cpp)
target_include_directories(rp_board_check_tests PRIVATE ../src)
target_link_libraries(rp_board_check_tests PRIVATE rp-cli-board rp-cli-testing GTest::gtest_main pthread)
target_compile_options(rp_board_check_tests PRIVATE -Wall -Wextra)

include(GoogleTest)
gtest_discover_tests(rp_board_check_tests PROPERTIES LABELS rp-board-check TIMEOUT 120)

add_custom_command(TARGET rp_board_check_tests POST_BUILD
    COMMAND rp_board_check_tests --gtest_brief=1
    COMMENT "Running rp-board-check unit tests")
