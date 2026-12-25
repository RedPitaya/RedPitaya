##
## Unit tests of e3_i2c_controller on the build host: the protocol and the command line on simulated
## modules with firmware 1.0, 1.1 and 1.2 (e3_i2c_tests) and against the source code of the firmware
## 1.2 on a simulated Arduino core (e3_firmware_tests).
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

include(GoogleTest)

function(add_e3_test name)
    add_executable(${name} ../src/e3_protocol.cpp ../src/e3_i2c_cli.cpp ${ARGN})
    target_include_directories(${name} PRIVATE ../src)
    target_link_libraries(${name} PRIVATE GTest::gtest_main pthread)
    target_compile_options(${name} PRIVATE -Wall -Wextra)
    gtest_discover_tests(${name} PROPERTIES LABELS e3_i2c TIMEOUT 60)
    add_custom_command(TARGET ${name} POST_BUILD
        COMMAND ${name} --gtest_brief=1
        COMMENT "Running ${name}")
endfunction()

add_e3_test(e3_i2c_tests test_e3_i2c.cpp)

add_e3_test(e3_firmware_tests test_e3_firmware.cpp)
target_include_directories(e3_firmware_tests PRIVATE firmware/stub)
set_property(SOURCE test_e3_firmware.cpp APPEND PROPERTY OBJECT_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/firmware/QSPI_eMMC_code_v1r2.ino)
