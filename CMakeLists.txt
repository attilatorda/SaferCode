cmake_minimum_required(VERSION 3.15)

# include/sc_version.h is the single source of truth for the version number.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/include/sc_version.h" _sc_version_lines
     REGEX "^#define SC_VERSION_(MAJOR|MINOR|PATCH) +[0-9]+")
foreach(_part MAJOR MINOR PATCH)
    string(REGEX MATCH "SC_VERSION_${_part} +([0-9]+)" _ "${_sc_version_lines}")
    set(_sc_${_part} "${CMAKE_MATCH_1}")
endforeach()

project(SaferCode
    VERSION ${_sc_MAJOR}.${_sc_MINOR}.${_sc_PATCH}
    DESCRIPTION "Memory safety building blocks for C"
    HOMEPAGE_URL "https://github.com/attilatorda/SaferCode"
    LANGUAGES C)

# Tests and examples are for people working on SaferCode, not for projects that
# pull it in with add_subdirectory().
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(SC_TOP_LEVEL ON)
else()
    set(SC_TOP_LEVEL OFF)
endif()

option(SC_DEBUG_SENTINEL "Enable sentinel memory checking" ON)
option(SAFERCODE_BUILD_TESTS "Build the SaferCode test suite" ${SC_TOP_LEVEL})
option(SAFERCODE_BUILD_EXAMPLES "Build the SaferCode examples and tutorials" ${SC_TOP_LEVEL})

if(SC_TOP_LEVEL)
    set(CMAKE_C_STANDARD 11)
    set(CMAKE_C_STANDARD_REQUIRED ON)
endif()

# SaferCode is header-only; expose its include/ directory as an INTERFACE library.
add_library(safercode INTERFACE)
target_include_directories(safercode INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
if(SC_DEBUG_SENTINEL)
    target_compile_definitions(safercode INTERFACE SC_DEBUG_SENTINEL)
endif()

# POSIX: the sentinel's background thread. Windows: sc_log.h network targets.
if(UNIX)
    set(THREADS_PREFER_PTHREAD_FLAG ON)
    find_package(Threads REQUIRED)
    target_link_libraries(safercode INTERFACE Threads::Threads)
elseif(WIN32)
    target_link_libraries(safercode INTERFACE ws2_32)
endif()

if(SAFERCODE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(SAFERCODE_BUILD_EXAMPLES)
    add_subdirectory(examples)
    add_subdirectory(tutorials)
endif()
