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
    test_markdown.cpp
    test_examples.cpp
    test_parse_fuzz.cpp
    test_describe.cpp
    test_result.cpp
    test_board.cpp
    test_rp_codes.cpp
    test_lint.cpp
    test_fpga.cpp
    test_locks.cpp
    test_lease.cpp
    test_units.cpp
    test_wait.cpp
    test_files.cpp
    test_stats.cpp
    fakes/hw_profiles_fake.cpp)
target_link_libraries(rp_cli_tests PRIVATE
    rp-cli-board
    rp-cli-files
    rp-cli-stats
    rp-cli-testing
    GTest::gtest_main
    pthread)
# rp.h and rp_hw-profiles.h: the tests compare the code tables and the model enum with them
target_include_directories(rp_cli_tests PRIVATE
    fakes
    ${CMAKE_CURRENT_SOURCE_DIR}/../../api/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../../api-hw-profiles/include)
# GoogleTest macros trip -Wpedantic/-Werror in some versions; the library itself keeps them.
target_compile_options(rp_cli_tests PRIVATE -Wno-error)

include(GoogleTest)
gtest_discover_tests(rp_cli_tests PROPERTIES LABELS rp_cli TIMEOUT 120)

add_custom_command(TARGET rp_cli_tests POST_BUILD
    COMMAND rp_cli_tests --gtest_brief=1
    COMMENT "Running rp-cli unit tests")

## The full check of the formats against the JSON Schemas (schema/validate.py, Python jsonschema).
## jsonschema is in the board image and on the boards; where it is missing the tests are skipped
## (exit 77). Nothing is installed for them. Run with ctest.
add_executable(rp_cli_samples samples.cpp)
target_link_libraries(rp_cli_samples PRIVATE rp-cli-testing)
target_compile_options(rp_cli_samples PRIVATE -Wno-error)
set(RP_CLI_SCHEMA_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../schema)
add_test(NAME rp_cli_schema_describe
    COMMAND sh -c "$<TARGET_FILE:rp_cli_samples> describe | python3 ${RP_CLI_SCHEMA_DIR}/validate.py ${RP_CLI_SCHEMA_DIR}/describe.schema.json -")
add_test(NAME rp_cli_schema_envelopes
    COMMAND sh -c "$<TARGET_FILE:rp_cli_samples> envelopes | python3 ${RP_CLI_SCHEMA_DIR}/validate.py ${RP_CLI_SCHEMA_DIR}/envelope.schema.json -")
set_tests_properties(rp_cli_schema_describe rp_cli_schema_envelopes PROPERTIES SKIP_RETURN_CODE 77 LABELS rp_cli)
