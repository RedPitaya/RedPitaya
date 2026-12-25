##
## Unit tests of e3_i2c_controller on the build host: the protocol and the command line on simulated
## modules with firmware 1.0, 1.1 and 1.2.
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

add_executable(e3_i2c_tests ../src/e3_protocol.cpp ../src/e3_i2c_cli.cpp test_e3_i2c.cpp)
target_include_directories(e3_i2c_tests PRIVATE ../src)
target_link_libraries(e3_i2c_tests PRIVATE GTest::gtest_main pthread)
target_compile_options(e3_i2c_tests PRIVATE -Wall -Wextra)

include(GoogleTest)
gtest_discover_tests(e3_i2c_tests PROPERTIES LABELS e3_i2c TIMEOUT 60)

add_custom_command(TARGET e3_i2c_tests POST_BUILD
    COMMAND e3_i2c_tests --gtest_brief=1
    COMMENT "Running e3_i2c_controller unit tests")
