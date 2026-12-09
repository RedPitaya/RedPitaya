##
## Unit tests of monitor on the build host: the old command line byte for byte and the new form
## (rp-cli) on fakes of librp (librp_fake.cpp), hw-profiles (rp-api/api-cli/tests/fakes) and
## /dev/mem. Offline builds can point FETCHCONTENT_SOURCE_DIR_GOOGLETEST to a local googletest checkout.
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

add_executable(monitor_tests
    ../src/legacy.cpp
    ../src/monitor_body.cpp
    ../src/monitor_spec.cpp
    ../src/devmem.cpp
    ../src/ams_monitor.cpp
    ../src/ams_readers.cpp
    ../src/dac_control.cpp
    ../src/hardware_info.cpp
    ${RP_ROOT}/rp-api/api-cli/tests/fakes/hw_profiles_fake.cpp
    librp_fake.cpp
    test_monitor.cpp)
target_include_directories(monitor_tests PRIVATE
    ../src
    .
    ${RP_ROOT}/rp-api/api/include
    ${RP_ROOT}/rp-api/api-hw/include
    ${RP_ROOT}/rp-api/api-hw-profiles/include
    ${RP_ROOT}/rp-api/api-cli/tests/fakes)
# the usage of the old form names the build as on the board ("version dev-devbuild")
target_compile_definitions(monitor_tests PRIVATE VERSION=dev REVISION=devbuild)
target_link_libraries(monitor_tests PRIVATE rp-cli-board rp-cli-testing GTest::gtest_main pthread)
target_compile_options(monitor_tests PRIVATE -Wall -Wextra)

include(GoogleTest)
gtest_discover_tests(monitor_tests PROPERTIES LABELS monitor TIMEOUT 120)

add_custom_command(TARGET monitor_tests POST_BUILD
    COMMAND monitor_tests --gtest_brief=1
    COMMENT "Running monitor unit tests")
