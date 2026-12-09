cmake_minimum_required(VERSION 3.14)

set(CMAKE_C_COMPILER "gcc")
set(CMAKE_CXX_COMPILER "g++")
set(CMAKE_CXX_STANDARD 20)
set(C_STANDARD 20)
set(CMAKE_VERBOSE_MAKEFILE OFF)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/output)

project(updater)

option(BUILD_UNIT_TESTS "Build and run the unit tests of the rp-cli side (host only)" OFF)

## On the board (ARM) the tool itself is built. On the build host only the unit tests of the option
## table, the router and the JSON listings are built, with a fake of the updater library.
if(${CMAKE_SYSTEM_PROCESSOR} MATCHES "arm")
    set(UPDATER_BUILD_TOOL ON)
else()
    set(UPDATER_BUILD_TOOL OFF)
endif()

if(NOT UPDATER_BUILD_TOOL)
    if(BUILD_UNIT_TESTS AND NOT CMAKE_CROSSCOMPILING)
        enable_testing()
        add_subdirectory(tests)
    else()
        message(STATUS "updater: nothing to build on ${CMAKE_SYSTEM_PROCESSOR} without BUILD_UNIT_TESTS")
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

set(CMAKE_INSTALL_RPATH ${r_paths})

include_directories(${INSTALL_DIR}/include)
include_directories(${INSTALL_DIR}/include/common)

file(GLOB SOURCES "src/*.cpp")
file(GLOB RP_HEADERS "src/*.h")

# -Wno-psabi: GCC notes about the ARM ABI change of GCC 7.1 (rp-cli JSON templates), as in profiles
add_compile_options(-mcpu=cortex-a9 -mfpu=neon-fp16 -fPIC -Wno-psabi)
add_compile_definitions(ARCH_ARM)
add_compile_options($<$<CONFIG:Debug>:-DTRACE_ENABLE>)
add_compile_options(-Wall -Wpedantic -Wextra -Wno-unused-parameter -Wno-unused-result -DVERSION=${VERSION} -DREVISION=${REVISION} $<$<CONFIG:Debug>:-g3> $<$<CONFIG:Release>:-Os>  -ffunction-sections -fdata-sections)


add_executable(${PROJECT_NAME} ${SOURCES})

target_link_directories(${PROJECT_NAME} PRIVATE ${INSTALL_DIR}/lib ${INSTALL_DIR}/lib/web)

# rp-cli-core (option table, JSON output, exit codes; rp-api/api-cli) is static like the other two:
# no new shared library under /opt/redpitaya/lib, which an install replaces while the updater runs
target_link_libraries(${PROJECT_NAME} PRIVATE -l:librp-updater.a -l:librp-websocket.a -l:librp-cli-core.a -lzip -lssl -lcrypto -lcurl -lm pthread)

install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION ${INSTALL_DIR}/bin)

unset(INSTALL_DIR CACHE)
