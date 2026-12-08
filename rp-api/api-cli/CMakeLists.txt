cmake_minimum_required(VERSION 3.14)

##
## rp-cli: the common library of the console tools (option tables, JSON output, exit codes).
## rp-cli-core has no dependencies besides the C++ standard library.
##
project(rp-cli CXX)

option(BUILD_UNIT_TESTS "Build and run the unit tests (host only)" OFF)
option(IS_INSTALL "Install the library" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/output)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/output)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/output)

if(NOT DEFINED INSTALL_DIR)
    message(WARNING "Installation path not set. Installation will be skipped")
    set(IS_INSTALL OFF)
endif()

if(NOT DEFINED VERSION)
    set(VERSION 0.00-0000)
endif()
if(NOT DEFINED REVISION)
    set(REVISION devbuild)
endif()

message(STATUS "VERSION=${VERSION}")
message(STATUS "REVISION=${REVISION}")
message(STATUS "CPU ARCH=${CMAKE_SYSTEM_PROCESSOR}")
message(STATUS "Install path ${INSTALL_DIR}")

if(${CMAKE_SYSTEM_PROCESSOR} MATCHES "arm")
    # -Wno-psabi: GCC notes about the ARM ABI change of GCC 7.1, as in streaming_manager and updater
    add_compile_options(-mcpu=cortex-a9 -mfpu=neon-fp16 -Wno-psabi)
    add_compile_definitions(ARCH_ARM)
endif()

add_compile_options(
    -Wall -Wextra -Wpedantic -Werror
    $<$<CONFIG:Debug>:-g3> $<$<CONFIG:Release>:-Os>
    -ffunction-sections -fdata-sections)

set(RP_CLI_CORE_SOURCES
    src/json.cpp
    src/error.cpp
    src/output.cpp
    src/run.cpp
    src/version.cpp
    src/spec.cpp
    src/parse.cpp
    src/help.cpp
    src/markdown.cpp
    src/describe.cpp
    src/result.cpp
    src/lint.cpp
    src/units.cpp
    src/wait.cpp)

add_library(rp-cli-core STATIC ${RP_CLI_CORE_SOURCES})
target_include_directories(rp-cli-core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
set_target_properties(rp-cli-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
# Only version.cpp uses them; the names do not clash with VERSION/REVISION of the tools.
set_source_files_properties(src/version.cpp PROPERTIES
    COMPILE_DEFINITIONS "RP_CLI_VERSION=${VERSION};RP_CLI_REVISION=${REVISION}")

# Running a tool body inside a unit test; no GoogleTest dependency.
add_library(rp-cli-testing STATIC src/testing.cpp)
target_link_libraries(rp-cli-testing PUBLIC rp-cli-core)
set_target_properties(rp-cli-testing PROPERTIES POSITION_INDEPENDENT_CODE ON)

# The board context: model facts from hw-profiles, ranges by model, librp/hw-profiles codes. Only the
# header of hw-profiles is needed here; the tool links rp-hw-profiles.
add_library(rp-cli-board STATIC src/board.cpp src/board_load.cpp src/board_model.cpp src/rp_codes.cpp src/fpga.cpp src/locks.cpp src/lease.cpp)
target_link_libraries(rp-cli-board PUBLIC rp-cli-core)
target_include_directories(rp-cli-board PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../api-hw-profiles/include)
set_target_properties(rp-cli-board PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Data files of the tools (--out): atomic files, TCP, sha256, CSV, and the BIN stream file of the
# streaming server (bin_lib, compiled from its sources: one format for both).
set(RP_CLI_BIN_LIB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../apps-tools/streaming_manager/src/common_lib)
add_library(rp-cli-files STATIC src/files.cpp ${RP_CLI_BIN_LIB_DIR}/bin_lib/bin_file.cpp)
# libcrypto: SHA-256 (the OS image has it; the updater links it too)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
target_link_libraries(rp-cli-files PUBLIC rp-cli-core OpenSSL::Crypto)
target_include_directories(rp-cli-files PUBLIC
    $<BUILD_INTERFACE:${RP_CLI_BIN_LIB_DIR}>
    $<INSTALL_INTERFACE:include>)
set_target_properties(rp-cli-files PROPERTIES POSITION_INDEPENDENT_CODE ON)

# The summary of a capture (levels, frequency, duty, edges, preview); no hardware, no dependencies.
add_library(rp-cli-stats STATIC src/stats.cpp)
target_link_libraries(rp-cli-stats PUBLIC rp-cli-core)
set_target_properties(rp-cli-stats PROPERTIES POSITION_INDEPENDENT_CODE ON)
# runs over every sample of a capture: -O2 even in the -Os release build
set_source_files_properties(src/stats.cpp PROPERTIES COMPILE_OPTIONS "-O2")

if(IS_INSTALL)
    install(TARGETS rp-cli-core rp-cli-testing rp-cli-board rp-cli-files rp-cli-stats ARCHIVE DESTINATION ${INSTALL_DIR}/lib)
    install(DIRECTORY include/rp-cli DESTINATION ${INSTALL_DIR}/include)
    install(FILES ${RP_CLI_BIN_LIB_DIR}/bin_lib/bin_format.h ${RP_CLI_BIN_LIB_DIR}/bin_lib/bin_file.h DESTINATION ${INSTALL_DIR}/include/bin_lib)
endif()

## The tests run on the build host only: the ecosystem build on the board image does not fetch
## GoogleTest.
if(BUILD_UNIT_TESTS AND NOT CMAKE_CROSSCOMPILING AND NOT ${CMAKE_SYSTEM_PROCESSOR} MATCHES "arm")
    enable_testing()
    add_subdirectory(tests)
endif()

unset(INSTALL_DIR CACHE)
