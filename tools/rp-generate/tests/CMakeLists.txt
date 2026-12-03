##
## Unit tests of rp-generate on the build host: the option table, the state file, the body against the fake board, --arb-file.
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

# the body runs against FakeHw; librp's headers give the types only
set(RP_SCOPE_COMMON ${RP_ROOT}/tools/rp-scope-common/src)
add_executable(rp_generate_tests
    ../src/gen_spec.cpp
    ${RP_SCOPE_COMMON}/gen_state.cpp
    ../src/gen_body.cpp
    ../src/arb_file.cpp
    ${RP_SCOPE_COMMON}/hw_fake.cpp
    ${RP_SCOPE_COMMON}/axi_mem.cpp
    ${RP_SCOPE_COMMON}/session.cpp
    ${RP_SCOPE_COMMON}/acq_core.cpp
    ${RP_SCOPE_COMMON}/gen_core.cpp
    ${RP_SCOPE_COMMON}/measure.cpp
    test_generate.cpp
    test_gen_body.cpp)
target_include_directories(rp_generate_tests PRIVATE ../src ${RP_SCOPE_COMMON} ${RP_ROOT}/rp-api/api/include)
target_link_libraries(rp_generate_tests PRIVATE rp-cli-board rp-cli-files rp-cli-testing GTest::gtest_main pthread)
target_compile_options(rp_generate_tests PRIVATE -Wall -Wextra)

include(GoogleTest)
gtest_discover_tests(rp_generate_tests PROPERTIES LABELS rp-generate TIMEOUT 120)

add_custom_command(TARGET rp_generate_tests POST_BUILD
    COMMAND rp_generate_tests --gtest_brief=1
    COMMENT "Running rp-generate unit tests")
