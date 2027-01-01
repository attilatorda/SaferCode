foreach(TUTORIAL
    01_why_arenas
    02_raii_resource_safety
    03_sentinel_debugging
    04_arena_pool_combo
    05_config_file_reader
    06_expression_evaluator
    07_http_request_parser
)
    add_executable(tutorial_${TUTORIAL} ${TUTORIAL}/solution.c)
    target_link_libraries(tutorial_${TUTORIAL} PRIVATE safercode)
endforeach()
