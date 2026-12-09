##
## Unit tests of led_control on the build host: the option table, the named form and the old form
## (legacy.cpp, run in a child process) on a fake of rp_hw and of the E3 probe (fake_hw.cpp).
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

add_executable(led_control_tests
    ../src/led_spec.cpp
    ../src/led_body.cpp
    ../src/legacy.cpp
    fake_hw.cpp
    test_led_control.cpp)
target_include_directories(led_control_tests PRIVATE ../src
    ${RP_ROOT}/rp-api/api-hw/include
    ${RP_ROOT}/rp-api/api-hw-profiles/include)
target_link_libraries(led_control_tests PRIVATE rp-cli-board rp-cli-testing GTest::gtest_main pthread)
target_compile_options(led_control_tests PRIVATE -Wall -Wextra)

include(GoogleTest)
gtest_discover_tests(led_control_tests PROPERTIES LABELS led_control TIMEOUT 120)

add_custom_command(TARGET led_control_tests POST_BUILD
    COMMAND led_control_tests --gtest_brief=1
    COMMENT "Running led_control unit tests")
