foreach(EXAMPLE
    01_hello_arena
    02_string_builder
    03_reftracker
    04_logging
    05_arena_scratch_pattern
    06_url_parser
    07_log_formatter
    08_word_wrapper
    09_csv_to_json
    10_context_alloc
    11_containers
    12_threads
    13_memory_map
    14_objects
    15_money_and_units
)
    sc_add_executable(example_${EXAMPLE} ${EXAMPLE}/main.c)
    sc_run_as_test(example.${EXAMPLE} example_${EXAMPLE})
endforeach()
target_compile_definitions(example_13_memory_map PRIVATE SC_MEMVIZ)
target_link_libraries(example_15_money_and_units PRIVATE SaferCode::types)
