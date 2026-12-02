##
## Unit tests of the JSON mode of profiles, on the build host. The hardware-profiles functions come
## from the fake of rp-api/api-cli/tests/fakes; rp-cli-core is built from rp-api/api-cli.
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

add_executable(profiles_tests
    ../src/json_mode.cpp
    ../src/text_mode.cpp
    ../src/profiles_spec.cpp
    ../src/status.cpp
    ${RP_ROOT}/rp-api/api-cli/tests/fakes/hw_profiles_fake.cpp
    test_json_mode.cpp
    test_text_mode.cpp
    test_status.cpp)
target_include_directories(profiles_tests PRIVATE
    ../src
    ${RP_ROOT}/rp-api/api-cli/tests/fakes
    ${RP_ROOT}/rp-api/api-hw-profiles/include)
target_link_libraries(profiles_tests PRIVATE rp-cli-board rp-cli-testing GTest::gtest_main pthread)
target_compile_options(profiles_tests PRIVATE -Wall -Wextra)

include(GoogleTest)
gtest_discover_tests(profiles_tests PROPERTIES LABELS profiles TIMEOUT 120)

add_custom_command(TARGET profiles_tests POST_BUILD
    COMMAND profiles_tests --gtest_brief=1
    COMMENT "Running profiles unit tests")
