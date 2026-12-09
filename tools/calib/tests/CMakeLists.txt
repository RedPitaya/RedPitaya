##
## Unit tests of the new form of calib, on the build host. The calibration library (rp-hw-calib)
## is compiled from its sources; the hardware profile is the fake of rp-api/api-cli/tests/fakes;
## the EEPROM is an image in memory (ZoneReader) and the old code is never run (LegacyRunner fake).
## fopen of an EEPROM path aborts the tests (test_calib.cpp, --wrap=fopen).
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

# rp-hw-calib for the host: its own CMake sets ARM flags and builds the Python module
set(HW_CALIB_DIR ${RP_ROOT}/rp-api/api-hw-calib)
add_library(hw-calib-host STATIC
    ${HW_CALIB_DIR}/src/calib.cpp
    ${HW_CALIB_DIR}/src/calib_common.cpp
    ${HW_CALIB_DIR}/src/calib_universal.cpp
    ${HW_CALIB_DIR}/src/rp_hw_calib.cpp)
target_include_directories(hw-calib-host PUBLIC
    ${HW_CALIB_DIR}/include
    ${HW_CALIB_DIR}/src
    ${RP_ROOT}/rp-api/api-hw-profiles/include)
target_compile_options(hw-calib-host PRIVATE -w)

add_executable(calib_tests
    ../src/calib_spec.cpp
    ../src/calib_report.cpp
    ../src/calib_body.cpp
    ../src/calib_backup.cpp
    ${RP_ROOT}/rp-api/api-cli/tests/fakes/hw_profiles_fake.cpp
    test_calib.cpp)
target_include_directories(calib_tests PRIVATE
    ../src
    ${RP_ROOT}/rp-api/api-cli/tests/fakes
    ${RP_ROOT}/rp-api/api-hw-profiles/include)
target_link_libraries(calib_tests PRIVATE rp-cli-board rp-cli-files rp-cli-testing hw-calib-host GTest::gtest_main pthread)
target_compile_options(calib_tests PRIVATE -Wall -Wextra)
# safety net: the tests must never open the EEPROM of the build host (an SPD EEPROM at 0-0050)
target_link_options(calib_tests PRIVATE -Wl,--wrap=fopen)

include(GoogleTest)
gtest_discover_tests(calib_tests PROPERTIES LABELS calib TIMEOUT 120)

add_custom_command(TARGET calib_tests POST_BUILD
    COMMAND calib_tests --gtest_brief=1
    COMMENT "Running calib unit tests")
