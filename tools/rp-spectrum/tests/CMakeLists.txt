##
## Unit tests of rp-spectrum on the build host: the option table, the
## body on FakeHw with the FFT of rp-dsp (compiled from its sources, without NEON).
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

# rp-dsp as the tool includes it ("math/rp_dsp.h"), its C++ fallbacks instead of NEON
set(RP_DSP ${RP_ROOT}/rp-api/api-dsp/src)
file(COPY ${RP_DSP}/rp_dsp.h DESTINATION ${CMAKE_CURRENT_BINARY_DIR}/include/math)
add_library(rp-dsp-host STATIC ${RP_DSP}/rp_dsp.cpp ${RP_DSP}/rp_math.cpp ${RP_DSP}/rp_algorithms.cpp ${RP_DSP}/kiss_fft/kiss_fft.cpp ${RP_DSP}/kiss_fft/kiss_fftr.cpp)
target_include_directories(rp-dsp-host PRIVATE ${RP_DSP} ${RP_DSP}/kiss_fft ${RP_ROOT}/rp-api/api/include/common)
target_compile_options(rp-dsp-host PRIVATE -w)

# the body runs against FakeHw; librp's headers give the types only
set(RP_SCOPE_COMMON ${RP_ROOT}/tools/rp-scope-common/src)
add_executable(rp_spectrum_tests
    ../src/spectrum_spec.cpp
    ../src/spectrum_body.cpp
    ${RP_SCOPE_COMMON}/hw_fake.cpp
    ${RP_SCOPE_COMMON}/session.cpp
    test_spectrum.cpp
    test_body.cpp)
target_include_directories(rp_spectrum_tests PRIVATE ../src ${RP_SCOPE_COMMON} ${RP_ROOT}/rp-api/api/include ${CMAKE_CURRENT_BINARY_DIR}/include)
target_link_libraries(rp_spectrum_tests PRIVATE rp-cli-board rp-cli-files rp-cli-testing rp-dsp-host GTest::gtest_main pthread)
target_compile_options(rp_spectrum_tests PRIVATE -Wall -Wextra)

include(GoogleTest)
gtest_discover_tests(rp_spectrum_tests PROPERTIES LABELS rp-spectrum TIMEOUT 120)

add_custom_command(TARGET rp_spectrum_tests POST_BUILD
    COMMAND rp_spectrum_tests --gtest_brief=1
    COMMENT "Running rp-spectrum unit tests")
