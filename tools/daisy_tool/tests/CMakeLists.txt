##
## Unit tests of daisy_tool on the build host: the option table, the named form and the old form
## (legacy.cpp, run in a child process) on a fake of librp (fake_rp.cpp).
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

add_executable(daisy_tool_tests
    ../src/daisy_spec.cpp
    ../src/daisy_body.cpp
    ../src/legacy.cpp
    fake_rp.cpp
    test_daisy_tool.cpp)
target_include_directories(daisy_tool_tests PRIVATE ../src
    ${RP_ROOT}/rp-api/api/include
    ${RP_ROOT}/rp-api/api-hw-profiles/include)
target_link_libraries(daisy_tool_tests PRIVATE rp-cli-board rp-cli-testing GTest::gtest_main pthread)
target_compile_options(daisy_tool_tests PRIVATE -Wall -Wextra)

include(GoogleTest)
gtest_discover_tests(daisy_tool_tests PROPERTIES LABELS daisy_tool TIMEOUT 120)

add_custom_command(TARGET daisy_tool_tests POST_BUILD
    COMMAND daisy_tool_tests --gtest_brief=1
    COMMENT "Running daisy_tool unit tests")
