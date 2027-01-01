foreach(TUTORIAL
    01_why_arenas
    02_raii_resource_safety
    03_sentinel_debugging
    04_arena_pool_combo
    05_config_file_reader
    06_expression_evaluator
    07_http_request_parser
)
    sc_add_executable(tutorial_${TUTORIAL} ${TUTORIAL}/solution.c)
    sc_run_as_test(tutorial.${TUTORIAL} tutorial_${TUTORIAL})
endforeach()
if(SAFERCODE_SANITIZE AND SAFERCODE_BUILD_TESTS)
    # This one leaks on purpose.
    set_tests_properties(tutorial.03_sentinel_debugging PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
endif()
