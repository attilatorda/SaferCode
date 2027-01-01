# The same mistakes in plain C and with SaferCode. Sanitizers would change what
# happens, and coverage data is lost when a case ends its process.
if(SAFERCODE_SANITIZE OR SAFERCODE_COVERAGE)
    return()
endif()
sc_add_executable(sc_compare compare.c)
target_compile_definitions(sc_compare PRIVATE SC_COMPARE_CHECKED)
sc_add_executable(sc_compare_pages compare.c)
target_compile_definitions(sc_compare_pages PRIVATE SC_COMPARE_CHECKED
    SC_SENTINEL_GUARD_PAGES SC_SENTINEL_STACK_DEPTH=12)
sc_add_executable(sc_compare_release compare.c)
add_test(NAME compare COMMAND sc_compare $<TARGET_FILE:sc_compare_pages> $<TARGET_FILE:sc_compare_release>)
