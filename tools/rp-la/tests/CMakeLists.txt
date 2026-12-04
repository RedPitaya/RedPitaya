##
## Unit tests of rp-la on the build host: the option table, RLE, the decoders, the body on a fake.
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

# the body runs against a fake logic analyzer; librp-la is not linked
add_executable(rp_la_tests
    ../src/la_spec.cpp
    ../src/la_body.cpp
    ../src/rle.cpp
    ../src/decoders.cpp
    test_la.cpp)
target_include_directories(rp_la_tests PRIVATE ../src)
target_link_libraries(rp_la_tests PRIVATE rp-cli-board rp-cli-files rp-cli-testing GTest::gtest_main pthread)
target_compile_options(rp_la_tests PRIVATE -Wall -Wextra)

include(GoogleTest)
gtest_discover_tests(rp_la_tests PROPERTIES LABELS rp-la TIMEOUT 120)

add_custom_command(TARGET rp_la_tests POST_BUILD
    COMMAND rp_la_tests --gtest_brief=1
    COMMENT "Running rp-la unit tests")
