# Build with -DCMAKE_BUILD_TYPE=Release, close other programs, then run
#   sc_benchmark sc_benchmark_checked
sc_add_executable(sc_benchmark benchmark.c)
sc_add_executable(sc_benchmark_checked benchmark.c)
target_compile_definitions(sc_benchmark_checked PRIVATE SC_BENCHMARK_CHECKED)
if(SAFERCODE_BUILD_TESTS)
    # Only whether they run; timings would mean nothing here.
    add_test(NAME benchmark.smoke COMMAND sc_benchmark --quick $<TARGET_FILE:sc_benchmark_checked>)
endif()
