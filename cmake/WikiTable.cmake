# Tables in the wiki that a program writes, so that they cannot be wrong.
#
#   sc_add_wiki_table(<test> <page> <program> [arguments])
#
# adds a test that fails if docs/wiki/<page>.md does not contain what the program
# prints. The target `wiki-tables` writes all of them again.
add_custom_target(wiki-tables)

function(sc_add_wiki_table test page program)
    set(_run ${CMAKE_COMMAND} "-DPROGRAM=$<TARGET_FILE:${program}>" "-DARGUMENTS=${ARGN}"
        "-DPAGE=${PROJECT_SOURCE_DIR}/docs/wiki/${page}.md")
    set(_script -P "${PROJECT_SOURCE_DIR}/cmake/UpdateWikiTable.cmake")
    add_test(NAME ${test} COMMAND ${_run} -DCHECK=ON ${_script})
    add_custom_target(${test}.update COMMAND ${_run} ${_script} VERBATIM)
    add_dependencies(wiki-tables ${test}.update)
endfunction()
