cmake_minimum_required(VERSION ${CMAKEVERS})
project(rpsa_client)

set(CMAKE_SKIP_INSTALL_ALL_DEPENDENCY true)

if(NOT DEFINED RP_PLATFORM)
  set(RP_PLATFORM OFF)
endif()

message(STATUS "${Yellow}Project=${PROJECT_NAME}${ColourReset}")
message(STATUS "RedPitaya platform=${RP_PLATFORM}")
message(STATUS "CPU ARCH=${CMAKE_SYSTEM_PROCESSOR}")
message(STATUS "Is install ${IS_INSTALL}")
message(STATUS "Install path ${INSTALL_DIR}")
message(STATUS "VERSION=${VERSION}")
message(STATUS "REVISION=${REVISION}")
message(STATUS "BUILD_NUMBER=${BUILD_NUMBER}")
message(STATUS "CLIENT_SUFFIX=${CLIENT_SUFFIX}")
message(STATUS "LINUX_VER=${LINUX_VER}")

message(STATUS "Compiler C path: ${CMAKE_C_COMPILER}")
message(STATUS "Compiler C ID: ${CMAKE_C_COMPILER_ID}")
message(STATUS "Compiler C version: ${CMAKE_C_COMPILER_VERSION}")
message(STATUS "Compiler C is part: ${CMAKE_COMPILER_IS_GNUC}")

message(STATUS "Compiler C++ path: ${CMAKE_CXX_COMPILER}")
message(STATUS "Compiler C++ ID: ${CMAKE_CXX_COMPILER_ID}")
message(STATUS "Compiler C++version: ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "Compiler C++ is part: ${CMAKE_COMPILER_IS_GNUCXX}")
message(STATUS "CMAKE_BUILD_TYPE ${CMAKE_BUILD_TYPE}")

if (${CMAKE_BUILD_TYPE} STREQUAL "Debug")
    message(STATUS "debug mode")
endif()

FILE(GLOB_RECURSE INC_ALL "*.h")

add_executable(${PROJECT_NAME} ${INC_ALL})

if (${CMAKE_BUILD_TYPE} STREQUAL "Release")
    target_link_options(${PROJECT_NAME} PRIVATE --static)
endif()

target_include_directories(${PROJECT_NAME}
    PUBLIC  ${PROJECT_SOURCE_DIR}
            ${CMAKE_BINARY_DIR}/bin/include
            )

list(APPEND headers
            ${PROJECT_SOURCE_DIR}/src/config.h
            ${PROJECT_SOURCE_DIR}/src/dac_streaming.h
            ${PROJECT_SOURCE_DIR}/src/help.h
            ${PROJECT_SOURCE_DIR}/src/gpio_client.h
            ${PROJECT_SOURCE_DIR}/src/panel.h
            ${PROJECT_SOURCE_DIR}/src/main.h
            ${PROJECT_SOURCE_DIR}/src/options.h
            ${PROJECT_SOURCE_DIR}/src/option_table.h
            ${PROJECT_SOURCE_DIR}/src/remote.h
            ${PROJECT_SOURCE_DIR}/src/records.h
            ${PROJECT_SOURCE_DIR}/src/search.h
            ${PROJECT_SOURCE_DIR}/src/streaming.h
            ${PROJECT_SOURCE_DIR}/src/test_helper.h
        )

list(APPEND src
            ${PROJECT_SOURCE_DIR}/src/config.cpp
            ${PROJECT_SOURCE_DIR}/src/dac_streaming.cpp
            ${PROJECT_SOURCE_DIR}/src/help.cpp
            ${PROJECT_SOURCE_DIR}/src/json_events.cpp
            ${PROJECT_SOURCE_DIR}/src/gpio_client.cpp
            ${PROJECT_SOURCE_DIR}/src/panel.cpp
            ${PROJECT_SOURCE_DIR}/src/main.cpp
            ${PROJECT_SOURCE_DIR}/src/options.cpp
            ${PROJECT_SOURCE_DIR}/src/option_table.cpp
            ${PROJECT_SOURCE_DIR}/src/remote.cpp
            ${PROJECT_SOURCE_DIR}/src/records.cpp
            ${PROJECT_SOURCE_DIR}/src/search.cpp
            ${PROJECT_SOURCE_DIR}/src/streaming.cpp
            ${PROJECT_SOURCE_DIR}/src/test_helper.cpp
        )

    target_sources(${PROJECT_NAME} PRIVATE ${src})

## --describe writes the JSON of the console tools of the board (rp-api/api-cli): its JSON class only,
## which needs nothing but the C++ standard library (also on Windows). A copy of streaming_manager
## outside the tree gives the path of rp-api/api-cli in RP_CLI_DIR.
set(RP_CLI_DIR ${PROJECT_SOURCE_DIR}/../../../../rp-api/api-cli CACHE PATH "rp-api/api-cli of the ecosystem")
if(NOT EXISTS ${RP_CLI_DIR}/src/json.cpp)
    message(FATAL_ERROR "rp-api/api-cli not found in ${RP_CLI_DIR}: set RP_CLI_DIR")
endif()
target_sources(${PROJECT_NAME} PRIVATE ${RP_CLI_DIR}/src/json.cpp)
target_include_directories(${PROJECT_NAME} PRIVATE ${RP_CLI_DIR}/include)

target_link_directories(${PROJECT_NAME}
    PRIVATE
    ${CMAKE_BINARY_DIR}/bin/
    ${CMAKE_BINARY_DIR}/lib/
    )

target_link_libraries(${PROJECT_NAME} PUBLIC config_net_lib dac_streaming_lib converter_lib streaming_lib reader_lib writer_lib bin_lib settings_lib data_lib logger_lib)

if(NOT WIN32)
    if (${CMAKE_BUILD_TYPE} STREQUAL "Release")
        target_link_libraries(${PROJECT_NAME} PRIVATE pthread -static-libstdc++ -static-libgcc)
    else()
        target_link_libraries(${PROJECT_NAME} PRIVATE pthread -lstdc++ -lgcc)
    endif()
else()
    set(WIN_SUFFIX -win)
    target_link_libraries(${PROJECT_NAME} PRIVATE -static pthread wsock32 ws2_32)
endif()

if(IS_INSTALL)
        install(TARGETS ${PROJECT_NAME}
            DESTINATION ${INSTALL_DIR}/streaming/rpsa_client-${VERSION}-${REVISION}${WIN_SUFFIX}${CLIENT_SUFFIX})

        install(CODE "execute_process(COMMAND zip -urj ${INSTALL_DIR}/streaming/rpsa_client-${VERSION}-${REVISION}${WIN_SUFFIX}${CLIENT_SUFFIX}.zip ${INSTALL_DIR}/streaming/rpsa_client-${VERSION}-${REVISION}${WIN_SUFFIX}${CLIENT_SUFFIX})")
        install(CODE "execute_process(COMMAND rm -rf ${INSTALL_DIR}/streaming/rpsa_client-${VERSION}-${REVISION}${WIN_SUFFIX}${CLIENT_SUFFIX})")
endif()
