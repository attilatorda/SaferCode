# The same suites are built twice: with the sentinel allocator and on top of
# plain malloc. CTest runs each suite as its own test, so they can run in
# parallel (ctest -j).
file(GLOB _suite_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/test_sc_*.c")
file(STRINGS framework/suites.inc _suites REGEX "^SUITE")
string(REGEX REPLACE "SUITE\\(([a-z0-9_]+)\\)" "\\1" _suites "${_suites}")

foreach(_variant guarded plain)
    set(_t sc_tests_${_variant})
    sc_add_executable(${_t} ${_suite_sources} test_children.c
        framework/sc_test.c framework/helper_tu.c)
    target_include_directories(${_t} PRIVATE framework)
    target_link_libraries(${_t} PRIVATE SaferCode::types)
    target_compile_definitions(${_t} PRIVATE
        SC_EXPECTED_MAJOR=${PROJECT_VERSION_MAJOR}
        SC_EXPECTED_MINOR=${PROJECT_VERSION_MINOR}
        SC_EXPECTED_PATCH=${PROJECT_VERSION_PATCH}
        SC_SENTINEL_CHECK_INTERVAL_MS=20
        SC_LOG_TIMEOUT_MS=400)
    if(_variant STREQUAL "guarded")
        target_compile_definitions(${_t} PRIVATE SC_TEST_GUARDED SC_REF_THREAD_SAFE)
    endif()
    set(_dir "${CMAKE_CURRENT_BINARY_DIR}/run_${_variant}")
    file(MAKE_DIRECTORY "${_dir}")
    foreach(_suite IN LISTS _suites)
        add_test(NAME ${_variant}.${_suite} COMMAND ${_t} ${_suite} WORKING_DIRECTORY "${_dir}")
    endforeach()
endforeach()

# Every feature together with every other one, see matrix/matrix.h. The wiki page is
# made by the program, and a test fails if it is not up to date.
file(GLOB _matrix_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/matrix/*.c")
foreach(_variant plain guarded pages memviz)
    set(_t sc_matrix_${_variant})
    sc_add_executable(${_t} ${_matrix_sources} framework/sc_test.c)
    target_include_directories(${_t} PRIVATE framework)
    target_link_libraries(${_t} PRIVATE SaferCode::types)
    target_compile_definitions(${_t} PRIVATE SC_TEST_NO_SUITES)
    if(NOT _variant STREQUAL "plain")
        target_compile_definitions(${_t} PRIVATE SC_TEST_GUARDED SC_REF_THREAD_SAFE)
    endif()
    set(_dir "${CMAKE_CURRENT_BINARY_DIR}/matrix_${_variant}")
    file(MAKE_DIRECTORY "${_dir}")
    foreach(_part inside beside through)
        add_test(NAME matrix.${_variant}.${_part} COMMAND ${_t} ${_part} WORKING_DIRECTORY "${_dir}")
    endforeach()
endforeach()
target_compile_definitions(sc_matrix_pages PRIVATE SC_SENTINEL_GUARD_PAGES)
target_compile_definitions(sc_matrix_memviz PRIVATE SC_MEMVIZ)
sc_add_wiki_table(matrix.wiki Feature-Matrix sc_matrix_plain page)

sc_add_executable(sc_test_no_grow test_no_grow.c)
add_test(NAME no_grow COMMAND sc_test_no_grow)
sc_add_executable(sc_test_sentinel_options test_sentinel_options.c)
add_test(NAME sentinel_options COMMAND sc_test_sentinel_options)
foreach(_case "0;1" "1;0" "0;1;1" "1;1;1" "0;0;0" "1;0;0")   # NDEBUG; expected; SC_ASSERT_ENABLED
    list(GET _case 0 _ndebug)
    list(GET _case 1 _on)
    list(LENGTH _case _length)
    set(_name assert_ndebug${_ndebug}_default)
    if(_length EQUAL 3)
        set(_name assert_ndebug${_ndebug}_set${_on})
    endif()
    sc_add_executable(sc_test_${_name} test_assert.c)
    target_compile_definitions(sc_test_${_name} PRIVATE WITH_NDEBUG=${_ndebug} EXPECT_ON=${_on})
    if(_length EQUAL 3)
        target_compile_definitions(sc_test_${_name} PRIVATE SC_ASSERT_ENABLED=${_on})
    endif()
    add_test(NAME ${_name} COMMAND sc_test_${_name})
endforeach()
sc_add_executable(sc_test_memviz test_memviz.c)
add_test(NAME memviz COMMAND sc_test_memviz)

# Every public header must compile when it is the first and only include, and
# when it is included twice.
file(GLOB _headers CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/include/*.h"
     "${PROJECT_SOURCE_DIR}/companion/include/*.h")
set(_header_sources)
foreach(_header IN LISTS _headers)
    get_filename_component(_name "${_header}" NAME_WE)
    set(_source "${CMAKE_CURRENT_BINARY_DIR}/headers/${_name}.c")
    file(GENERATE OUTPUT "${_source}"
         CONTENT "#include \"${_name}.h\"\n#include \"${_name}.h\"\nint sc_header_${_name}(void);\nint sc_header_${_name}(void) { return 0; }\n")
    list(APPEND _header_sources "${_source}")
endforeach()
sc_add_executable(sc_test_headers headers_main.c ${_header_sources})
target_link_libraries(sc_test_headers PRIVATE SaferCode::types)
# Strict C11 (-std=c11 rather than gnu11) hides POSIX functions.
set_target_properties(sc_test_headers PROPERTIES C_EXTENSIONS OFF)

# Mistakes that must not compile. With MSVC, the compiler only works outside of the
# build if its environment is set up, so leave it out.
if(NOT CMAKE_C_COMPILER_ID STREQUAL "MSVC")
    set(_compile ${CMAKE_C_COMPILER} -std=c11 -fsyntax-only "-I${PROJECT_SOURCE_DIR}/include"
        "-I${PROJECT_SOURCE_DIR}/companion/include")
    if(CMAKE_OSX_SYSROOT)
        list(APPEND _compile -isysroot "${CMAKE_OSX_SYSROOT}")
    endif()
    if(NOT CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
        set(_to_code ${_compile})
        list(REMOVE_ITEM _to_code -fsyntax-only)
        add_test(NAME assert_code COMMAND ${CMAKE_COMMAND} "-DCOMPILE=${_to_code}"
            "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/assert_code" -P "${CMAKE_CURRENT_SOURCE_DIR}/assert_code.cmake")
    endif()
    list(APPEND _compile "${CMAKE_CURRENT_SOURCE_DIR}/misuse.c")
    add_test(NAME misuse.none COMMAND ${_compile})
    add_test(NAME misuse.wrong_parent COMMAND ${_compile} -DWRONG_PARENT)
    add_test(NAME misuse.parent_not_first COMMAND ${_compile} -DPARENT_NOT_FIRST)
    add_test(NAME misuse.newer_version COMMAND ${_compile} -DNEWER_VERSION)
    add_test(NAME misuse.mixed_units COMMAND ${_compile} -DMIXED_UNITS)
    set_tests_properties(misuse.mixed_units PROPERTIES PASS_REGULAR_EXPRESSION "error: .*(seconds|incompatible)")
    set_tests_properties(misuse.wrong_parent PROPERTIES PASS_REGULAR_EXPRESSION "dog must begin with")
    set_tests_properties(misuse.parent_not_first PROPERTIES PASS_REGULAR_EXPRESSION "cat must begin with")
    set_tests_properties(misuse.newer_version PROPERTIES PASS_REGULAR_EXPRESSION "error: static")
endif()

# Install to a temporary folder, then build a small project against it. The
# sanitizers and coverage flags would not reach that project.
if(SAFERCODE_INSTALL AND NOT SAFERCODE_SANITIZE AND NOT SAFERCODE_COVERAGE)
    set(_prefix "${CMAKE_CURRENT_BINARY_DIR}/packaging/prefix")
    add_test(NAME package.install
        COMMAND ${CMAKE_COMMAND} --install "${PROJECT_BINARY_DIR}" --config $<CONFIG> --prefix "${_prefix}")
    set_tests_properties(package.install PROPERTIES FIXTURES_SETUP installed)
    set(_ways package subdirectory)
    find_package(PkgConfig QUIET)
    if(PKG_CONFIG_FOUND AND NOT CMAKE_C_COMPILER_ID STREQUAL "MSVC" AND NOT CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
        list(APPEND _ways pkgconfig)
    endif()
    foreach(_how IN LISTS _ways)
        add_test(NAME package.${_how} COMMAND ${CMAKE_COMMAND}
            -DHOW=${_how} "-DPREFIX=${_prefix}" "-DSOURCE=${PROJECT_SOURCE_DIR}"
            "-DDIR=${CMAKE_CURRENT_BINARY_DIR}/packaging/${_how}"
            "-DGENERATOR=${CMAKE_GENERATOR}" "-DCOMPILER=${CMAKE_C_COMPILER}"
            -DCONFIG=$<CONFIG> -DWANTED_VERSION=${PROJECT_VERSION}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/packaging/run.cmake")
        set_tests_properties(package.${_how} PROPERTIES FIXTURES_REQUIRED installed)
    endforeach()
endif()

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND AND NOT Python3_VERSION VERSION_LESS 3.9)
    add_test(NAME checker COMMAND Python3::Interpreter tools/sc_checker/sc_check.py --disable raw-alloc
        include companion examples tutorials programs tests compare benchmarks
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
endif()

# The code in the documentation has to compile.
if(Python3_FOUND AND CMAKE_C_COMPILER_ID STREQUAL "GNU")
    add_test(NAME docs.snippets COMMAND Python3::Interpreter
        "${PROJECT_SOURCE_DIR}/tools/check_snippets.py" --cc "${CMAKE_C_COMPILER}")
endif()
