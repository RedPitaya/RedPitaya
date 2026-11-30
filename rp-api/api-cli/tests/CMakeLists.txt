##
## Unit tests for rp-cli. Built only when BUILD_UNIT_TESTS is ON (host) and run right after the build.
## Offline builds can point FETCHCONTENT_SOURCE_DIR_GOOGLETEST to a local googletest checkout.
##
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

add_executable(rp_cli_tests
    test_json.cpp
    test_error.cpp
    test_output.cpp
    test_run.cpp
    test_spec.cpp
    test_parse.cpp
    test_help.cpp
    test_parse_fuzz.cpp)
target_link_libraries(rp_cli_tests PRIVATE
    rp-cli-testing
    GTest::gtest_main
    pthread)
# GoogleTest macros trip -Wpedantic/-Werror in some versions; the library itself keeps them.
target_compile_options(rp_cli_tests PRIVATE -Wno-error)

include(GoogleTest)
gtest_discover_tests(rp_cli_tests PROPERTIES LABELS rp_cli TIMEOUT 120)

add_custom_command(TARGET rp_cli_tests POST_BUILD
    COMMAND rp_cli_tests --gtest_brief=1
    COMMENT "Running rp-cli unit tests")
