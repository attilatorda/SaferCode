# Omnibus binary that runs all suites
add_executable(test_all test_all.c)
target_include_directories(test_all PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/framework)
target_link_libraries(test_all PRIVATE safercode)
target_compile_definitions(test_all PRIVATE
    SC_EXPECTED_MAJOR=${PROJECT_VERSION_MAJOR}
    SC_EXPECTED_MINOR=${PROJECT_VERSION_MINOR}
    SC_EXPECTED_PATCH=${PROJECT_VERSION_PATCH})
add_test(NAME all COMMAND test_all)
