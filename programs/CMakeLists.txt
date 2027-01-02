# Small tools built with SaferCode. Each folder has the program (NAME.c and main.c), its unit
# tests (test.c), and a README.md that shows how to use it.
set(PROGRAMS bill diff home json kv letters mail markdown maze pack picture todo weblog words)

foreach(PROGRAM ${PROGRAMS})
    set(_program program_${PROGRAM})
    sc_add_executable(${_program} ${PROGRAM}/${PROGRAM}.c ${PROGRAM}/main.c)
    target_link_libraries(${_program} PRIVATE SaferCode::types)
    set_target_properties(${_program} PROPERTIES OUTPUT_NAME ${PROGRAM})
    if(SAFERCODE_BUILD_TESTS)
        sc_add_executable(${_program}_test ${PROGRAM}/test.c)
        target_link_libraries(${_program}_test PRIVATE SaferCode::types)
        target_include_directories(${_program}_test PRIVATE .)
        sc_run_as_test(program.${PROGRAM} ${_program}_test)
    endif()
endforeach()

# The commands in the README files have to print what it says there.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(SAFERCODE_BUILD_TESTS AND Python3_FOUND AND NOT Python3_VERSION VERSION_LESS 3.9)
    add_test(NAME program.readmes COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/check_readmes.py" $<TARGET_FILE_DIR:program_mail>)
endif()
