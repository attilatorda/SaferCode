# What SaferCode adds to modern C: one claim for each feature, and code that shows it.
# The program writes the table in the wiki.
sc_add_executable(sc_compare_modern modern.c "${PROJECT_SOURCE_DIR}/tests/framework/sc_test.c")
target_include_directories(sc_compare_modern PRIVATE "${PROJECT_SOURCE_DIR}/tests/framework")
target_link_libraries(sc_compare_modern PRIVATE SaferCode::types)
target_compile_definitions(sc_compare_modern PRIVATE SC_TEST_NO_SUITES SC_TEST_GUARDED SC_MEMVIZ)
sc_add_wiki_table(compare.modern Compared-With-Modern-C sc_compare_modern)

# The same mistakes in plain C and with SaferCode. Sanitizers would change what
# happens, and coverage data is lost when a case ends its process. The table is about
# 64-bit programs: in others, the same mistakes hit other data.
if(SAFERCODE_SANITIZE OR SAFERCODE_COVERAGE OR CMAKE_SIZEOF_VOID_P EQUAL 4)
    return()
endif()
sc_add_executable(sc_compare compare.c)
target_compile_definitions(sc_compare PRIVATE SC_COMPARE_CHECKED)
sc_add_executable(sc_compare_pages compare.c)
target_compile_definitions(sc_compare_pages PRIVATE SC_COMPARE_CHECKED
    SC_SENTINEL_GUARD_PAGES SC_SENTINEL_STACK_DEPTH=12)
sc_add_executable(sc_compare_release compare.c)
add_test(NAME compare COMMAND sc_compare $<TARGET_FILE:sc_compare_pages> $<TARGET_FILE:sc_compare_release>)
