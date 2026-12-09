##
## Unit tests of the updater on the build host: the option table, the router between the old parser
## and rp-cli, the old parser itself, the JSON listings on a fake of the updater library (no network).
## rp-cli-core is built from rp-api/api-cli. Offline builds can point
## FETCHCONTENT_SOURCE_DIR_GOOGLETEST to a local googletest checkout.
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

add_executable(updater_tests
    ../src/cli.cpp
    ../src/options.cpp
    ../src/updater_spec.cpp
    test_updater.cpp)
# options.cpp: the header of the updater library for ECOSYSTEM_DOWNLOAD_PATH only
target_include_directories(updater_tests PRIVATE ../src ${RP_ROOT}/rp-api/api-updater/src)
target_link_libraries(updater_tests PRIVATE rp-cli-testing rp-cli-core GTest::gtest_main pthread)
target_compile_options(updater_tests PRIVATE -Wall -Wextra)

include(GoogleTest)
gtest_discover_tests(updater_tests PROPERTIES LABELS updater TIMEOUT 120)

add_custom_command(TARGET updater_tests POST_BUILD
    COMMAND updater_tests --gtest_brief=1
    COMMENT "Running updater unit tests")
