cmake_minimum_required(VERSION 3.15)

# include/sc_version.h is the single source of truth for the version number.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/include/sc_version.h" _sc_version_lines
     REGEX "^#define SC_VERSION_(MAJOR|MINOR|PATCH) +[0-9]+")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/sc_version.h")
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

set(SC_DEBUG_SENTINEL AUTO CACHE STRING
    "Check memory with the sentinel allocator: ON, OFF, or AUTO for Debug builds only")
set_property(CACHE SC_DEBUG_SENTINEL PROPERTY STRINGS AUTO ON OFF)
set(SAFERCODE_SANITIZE "" CACHE STRING "Sanitizers for SaferCode's own tests, e.g. address,undefined")
option(SAFERCODE_WERROR "Treat warnings in SaferCode's own code as errors" OFF)
option(SAFERCODE_BUILD_TESTS "Build the SaferCode test suite" ${SC_TOP_LEVEL})
option(SAFERCODE_BUILD_EXAMPLES "Build the SaferCode examples, tutorials and programs" ${SC_TOP_LEVEL})
option(SAFERCODE_BUILD_BENCHMARKS "Build the SaferCode benchmarks" OFF)
option(SAFERCODE_COVERAGE "Measure test coverage (GCC only)" OFF)
option(SAFERCODE_INSTALL "Generate the install target" ${SC_TOP_LEVEL})

if(SC_TOP_LEVEL)
    get_property(_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    if(NOT _multi_config AND NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Debug CACHE STRING "Debug, Release, RelWithDebInfo or MinSizeRel" FORCE)
    endif()
    set(CMAKE_C_STANDARD 11)
    set(CMAKE_C_STANDARD_REQUIRED ON)
    include(cmake/CompilerWarnings.cmake)
    if(SAFERCODE_SANITIZE)
        if(MSVC)
            add_compile_options(/fsanitize=${SAFERCODE_SANITIZE})
        else()
            add_compile_options(-fsanitize=${SAFERCODE_SANITIZE} -fno-sanitize-recover=all -fno-omit-frame-pointer)
            add_link_options(-fsanitize=${SAFERCODE_SANITIZE})
        endif()
    endif()
    if(SAFERCODE_COVERAGE)
        # Without -fkeep-inline-functions, a function that no test calls would
        # be missing from the report instead of counting as not covered.
        add_compile_options(--coverage -O0 -fkeep-inline-functions)
        add_link_options(--coverage)
    endif()
endif()

# SaferCode is header-only; expose its include/ directory as an INTERFACE library.
# Link to SaferCode::safercode, which works with add_subdirectory() and with
# find_package().
include(GNUInstallDirs)
add_library(safercode INTERFACE)
add_library(SaferCode::safercode ALIAS safercode)
target_include_directories(safercode INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/safercode>
)
if(SC_DEBUG_SENTINEL STREQUAL "AUTO")
    target_compile_definitions(safercode INTERFACE $<$<CONFIG:Debug>:SC_DEBUG_SENTINEL>)
elseif(SC_DEBUG_SENTINEL)
    target_compile_definitions(safercode INTERFACE SC_DEBUG_SENTINEL)
endif()

if(WIN32)
    # MinGW: C99 printf formats such as %zu. Other compilers ignore it.
    target_compile_definitions(safercode INTERFACE __USE_MINGW_ANSI_STDIO=1)
endif()

# POSIX: the sentinel's background thread. Windows: sc_log.h network targets.
if(UNIX)
    set(THREADS_PREFER_PTHREAD_FLAG ON)
    find_package(Threads REQUIRED)
    target_link_libraries(safercode INTERFACE Threads::Threads)
elseif(WIN32)
    target_link_libraries(safercode INTERFACE ws2_32)
endif()

# The companion library: types for values that are easy to mix up, sc_money.h and
# sc_units.h. Link to SaferCode::types, which brings SaferCode with it.
add_library(safercode_types INTERFACE)
add_library(SaferCode::types ALIAS safercode_types)
set_target_properties(safercode_types PROPERTIES EXPORT_NAME types)
target_include_directories(safercode_types INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/companion/include>)
target_link_libraries(safercode_types INTERFACE safercode)

if(SAFERCODE_INSTALL)
    include(cmake/Install.cmake)
endif()
if(SAFERCODE_BUILD_TESTS)
    enable_testing()
    include(cmake/WikiTable.cmake)
    add_subdirectory(tests)
    add_subdirectory(compare)
endif()
if(SAFERCODE_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()
if(SAFERCODE_BUILD_EXAMPLES)
    add_subdirectory(examples)
    add_subdirectory(tutorials)
    add_subdirectory(programs)
endif()
