cmake_minimum_required(VERSION 3.14)

##
## Golden files of --describe: every console tool on rp-cli, every board model.
## Built on the build host only, with the real hw-profiles compiled from its sources and without
## librp: the tables of the tools must not need it (tools.cpp).
##
##   cmake -S tools/golden -B build-golden && cmake --build build-golden
##   ctest --test-dir build-golden              # check: cli_golden (the files and the READMEs of the tools)
##   cmake --build build-golden -t golden_update  # write the files and the READMEs after an intended change
##
project(cli-golden CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(${CMAKE_SYSTEM_PROCESSOR} MATCHES "arm" OR CMAKE_CROSSCOMPILING)
    message(STATUS "cli-golden: the golden files are made on the build host, nothing to build here")
    return()
endif()

set(RP_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)

# rp-cli-core and rp-cli-board, without their own tests
set(BUILD_UNIT_TESTS OFF)
add_subdirectory(${RP_ROOT}/rp-api/api-cli ${CMAKE_BINARY_DIR}/rp-cli EXCLUDE_FROM_ALL)

# hw-profiles for the host: its own CMake sets ARM flags; the sources are portable
file(GLOB HW_PROFILES_SOURCES ${RP_ROOT}/rp-api/api-hw-profiles/src/*.cpp)
add_library(hw-profiles-host STATIC ${HW_PROFILES_SOURCES})
target_include_directories(hw-profiles-host PUBLIC
    ${RP_ROOT}/rp-api/api-hw-profiles/include
    ${RP_ROOT}/rp-api/api-hw-profiles/src)
target_compile_options(hw-profiles-host PRIVATE -w)

# rpsa_client: its option table needs only the JSON class of rp-cli
set(RPSA_CLIENT_SRC ${RP_ROOT}/apps-tools/streaming_manager/src/rpsa_client/src)

add_executable(cli_describe_all
    cli_describe_all.cpp
    tools.cpp
    ${RP_ROOT}/tools/profiles/src/profiles_spec.cpp
    ${RP_ROOT}/tools/lease/src/lease_spec.cpp
    ${RP_ROOT}/tools/rp-board-check/src/check_spec.cpp
    ${RP_ROOT}/tools/rp-generate/src/gen_spec.cpp
    ${RP_ROOT}/tools/rp-acquire/src/acq_spec.cpp
    ${RP_ROOT}/tools/rp-measure/src/meas_spec.cpp
    ${RP_ROOT}/tools/dio/src/dio_spec.cpp
    ${RP_ROOT}/tools/rp-la/src/la_spec.cpp
    ${RP_ROOT}/tools/rp-la/src/decoders.cpp
    ${RP_ROOT}/tools/rp-la/src/rle.cpp
    ${RP_ROOT}/tools/monitor/src/monitor_spec.cpp
    ${RP_ROOT}/tools/rp-spectrum/src/spectrum_spec.cpp
    ${RP_ROOT}/tools/bode/src/bode_spec.cpp
    ${RP_ROOT}/tools/lcr/src/lcr_spec.cpp
    ${RP_ROOT}/tools/led_control/src/led_spec.cpp
    ${RP_ROOT}/tools/daisy_tool/src/daisy_spec.cpp
    ${RP_ROOT}/tools/updater/src/updater_spec.cpp
    ${RP_ROOT}/tools/calib/src/calib_spec.cpp
    ${RPSA_CLIENT_SRC}/option_table.cpp)
target_include_directories(cli_describe_all PRIVATE ${RP_ROOT}/tools/profiles/src ${RP_ROOT}/tools/lease/src ${RP_ROOT}/tools/rp-generate/src
    ${RP_ROOT}/tools/rp-acquire/src ${RP_ROOT}/tools/rp-measure/src ${RP_ROOT}/tools/dio/src ${RP_ROOT}/tools/rp-la/src ${RP_ROOT}/tools/rp-board-check/src
    ${RP_ROOT}/tools/monitor/src ${RP_ROOT}/tools/rp-spectrum/src ${RP_ROOT}/tools/bode/src ${RP_ROOT}/tools/lcr/src ${RP_ROOT}/tools/led_control/src ${RP_ROOT}/tools/daisy_tool/src ${RP_ROOT}/tools/updater/src ${RP_ROOT}/tools/calib/src ${RPSA_CLIENT_SRC})
target_link_libraries(cli_describe_all PRIVATE rp-cli-board rp-cli-files rp-cli-stats rp-cli-testing rp-cli-core hw-profiles-host)
# the READMEs of the tools: README.intro.md + the description, relative to the root of the repository
get_filename_component(RP_ROOT_REAL ${RP_ROOT} REALPATH)
target_compile_definitions(cli_describe_all PRIVATE RP_GOLDEN_SOURCE_ROOT="${RP_ROOT_REAL}")
target_compile_options(cli_describe_all PRIVATE -Wall -Wextra -Wpedantic -Werror)

set(GOLDEN_DIR ${CMAKE_CURRENT_SOURCE_DIR}/describe)

enable_testing()
add_test(NAME cli_golden COMMAND cli_describe_all --check ${GOLDEN_DIR})
set_tests_properties(cli_golden PROPERTIES LABELS golden)

add_custom_target(golden_update
    COMMAND cli_describe_all --update ${GOLDEN_DIR}
    DEPENDS cli_describe_all
    COMMENT "Writing the golden files of --describe")
