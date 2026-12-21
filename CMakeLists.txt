cmake_minimum_required(VERSION 3.24)

# Single source of truth for Semantic Versioning (e.g. 0.1.2-alpha.1)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" RAW_VERSION)
string(STRIP "${RAW_VERSION}" FULL_SEMVER)

string(REGEX MATCH "^([0-9]+)\\.([0-9]+)\\.([0-9]+)(-([0-9A-Za-z\\.\\-]+))?$" VERSION_MATCH "${FULL_SEMVER}")
if(NOT VERSION_MATCH)
    message(FATAL_ERROR "Invalid SemVer in VERSION file: '${FULL_SEMVER}'")
endif()

set(MOD_VERSION_MAJOR "${CMAKE_MATCH_1}")
set(MOD_VERSION_MINOR "${CMAKE_MATCH_2}")
set(MOD_VERSION_PATCH "${CMAKE_MATCH_3}")
set(MOD_VERSION_PRERELEASE "${CMAKE_MATCH_5}")
set(MOD_PROTOCOL_VERSION 2)

project(
    STRTimeWeatherSync
    VERSION ${MOD_VERSION_MAJOR}.${MOD_VERSION_MINOR}.${MOD_VERSION_PATCH}.0
    DESCRIPTION "Skyrim Together Reborn - Time & Weather Sync (ENB-aware)"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Use upstream alandtse/CommonLibSSE-NG (v22.2.0+) with full Skyrim 1.7.104 + Address Library support
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(extern/CommonLibSSE-NG EXCLUDE_FROM_ALL)
include(extern/CommonLibSSE-NG/cmake/CommonLibSSE.cmake)

find_package(spdlog CONFIG REQUIRED)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Version.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/Version.h"
    @ONLY
)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/plugin.rc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/plugin.rc"
    @ONLY
)

set(SOURCES
    src/PCH.h
    src/Config.h
    src/Config.cpp
    src/Protocol.h
    src/FormResolver.h
    src/FormResolver.cpp
    src/Network.h
    src/Network.cpp
    src/SkySync.h
    src/SkySync.cpp
    src/main.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/generated/Version.h"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/plugin.rc"
)

add_commonlibsse_plugin(
    ${PROJECT_NAME}
    AUTHOR "STR Time & Weather Sync Contributors"
    MINIMUM_SKSE_VERSION 0.0.0.0
    SOURCES ${SOURCES}
)

target_include_directories(
    ${PROJECT_NAME}
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_BINARY_DIR}/generated"
)

target_precompile_headers(
    ${PROJECT_NAME}
    PRIVATE
        src/PCH.h
)

target_link_libraries(
    ${PROJECT_NAME}
    PRIVATE
        spdlog::spdlog
        ws2_32
        iphlpapi
)

target_compile_definitions(
    ${PROJECT_NAME}
    PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        UNICODE
        _UNICODE
)

if(MSVC)
    target_compile_options(
        ${PROJECT_NAME}
        PRIVATE
            /W4
            /permissive-
            /utf-8
    )
endif()
