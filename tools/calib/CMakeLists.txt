cmake_minimum_required(VERSION 3.14)

set(CMAKE_C_COMPILER "gcc")
set(CMAKE_CXX_COMPILER "g++")
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/output)

project(calib)

option(BUILD_UNIT_TESTS "Build and run the unit tests of the new form (host only)" OFF)

## On the board (ARM) the tool itself is built. On the build host only the unit tests of the new
## form are built, against the calibration library compiled from its sources, a fake hardware
## profile and a fake EEPROM (tests/).
if(${CMAKE_SYSTEM_PROCESSOR} MATCHES "arm")
    set(CALIB_BUILD_TOOL ON)
else()
    set(CALIB_BUILD_TOOL OFF)
endif()

if(NOT CALIB_BUILD_TOOL)
    if(BUILD_UNIT_TESTS AND NOT CMAKE_CROSSCOMPILING)
        enable_testing()
        add_subdirectory(tests)
    else()
        message(STATUS "calib: nothing to build on ${CMAKE_SYSTEM_PROCESSOR} without BUILD_UNIT_TESTS")
    endif()
    return()
endif()

if(NOT DEFINED INSTALL_DIR)
    message(FATAL_ERROR,"Installation path not set.")
endif()

if(NOT DEFINED VERSION)
    set(VERSION dev)
endif()

if(NOT DEFINED REVISION)
    set(REVISION devbuild)
endif()

if(NOT DEFINED BUILD_NUMBER)
  set(BUILD_NUMBER devbuild)
endif()

message(STATUS "Install path ${INSTALL_DIR}")
message(STATUS "VERSION=${VERSION}")
message(STATUS "REVISION=${REVISION}")
message(STATUS "BUILD_NUMBER=${BUILD_NUMBER}")
message(STATUS "LINUX_VER=${LINUX_VER}")

message(STATUS "Compiler C path: ${CMAKE_C_COMPILER}")
message(STATUS "Compiler C ID: ${CMAKE_C_COMPILER_ID}")
message(STATUS "Compiler C version: ${CMAKE_C_COMPILER_VERSION}")
message(STATUS "Compiler C is part: ${CMAKE_COMPILER_IS_GNUC}")

message(STATUS "Compiler C++ path: ${CMAKE_CXX_COMPILER}")
message(STATUS "Compiler C++ ID: ${CMAKE_CXX_COMPILER_ID}")
message(STATUS "Compiler C++version: ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "Compiler C++ is part: ${CMAKE_COMPILER_IS_GNUCXX}")

list(APPEND r_paths
    /opt/redpitaya/lib
    /opt/redpitaya/lib/web
)

# set(CMAKE_INSTALL_RPATH ${r_paths})

include_directories(${INSTALL_DIR}/include)

file(GLOB SOURCES "src/*.cpp")
file(GLOB RP_HEADERS "src/*.h")

list(APPEND r_paths
    /opt/redpitaya/lib
    /opt/redpitaya/lib/web
)

set(CMAKE_INSTALL_RPATH ${r_paths})

# -Wno-psabi: GCC notes about the ARM ABI change of GCC 7.1 (rp-cli JSON templates)
add_compile_options(-mcpu=cortex-a9 -mfpu=neon-fp16 -fPIC -Wno-psabi)
add_compile_definitions(ARCH_ARM)
add_compile_options($<$<CONFIG:Debug>:-DTRACE_ENABLE>)
add_compile_options(-Wall -Wpedantic -Wextra -DVERSION=${VERSION} -DREVISION=${REVISION} $<$<CONFIG:Debug>:-g3> $<$<CONFIG:Release>:-Os>)

add_executable(${PROJECT_NAME} ${SOURCES})


target_link_directories(${PROJECT_NAME} PRIVATE ${INSTALL_DIR}/lib)
# rp-cli-board, rp-cli-files, rp-cli-core: the new form (option table, JSON output, exit codes, the
# --out file of --backup; rp-api/api-cli); crypto: MD5 of the backup file (as rp-updater)
target_link_libraries(${PROJECT_NAME} PRIVATE rp-cli-board rp-cli-files rp-cli-core rp rp-updater rp-hw-calib rp-hw-profiles crypto m)

install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION ${INSTALL_DIR}/bin)

unset(INSTALL_DIR CACHE)
