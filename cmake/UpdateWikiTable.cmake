# Put the output of PROGRAM between the two marks in PAGE. With CHECK, only look
# whether it is there. See WikiTable.cmake.
set(_begin "<!-- generated: begin -->")
set(_end "<!-- generated: end -->")

execute_process(COMMAND "${PROGRAM}" ${ARGUMENTS} RESULT_VARIABLE _failed OUTPUT_VARIABLE _table
    ENCODING NONE)          # it is UTF-8, whatever the console uses
if(_failed)
    message(FATAL_ERROR "${PROGRAM} failed: ${_failed}\n${_table}")
endif()
file(READ "${PAGE}" _page)
string(REPLACE "\r" "" _table "${_table}")
string(REPLACE "\r" "" _old "${_page}")

string(FIND "${_old}" "${_begin}" _from)
string(FIND "${_old}" "${_end}" _to)
if(_from LESS 0 OR _to LESS _from)
    message(FATAL_ERROR "${PAGE} has no place for the table: ${_begin} and ${_end}")
endif()
string(LENGTH "${_begin}" _length)
math(EXPR _from "${_from} + ${_length}")
string(SUBSTRING "${_old}" 0 ${_from} _before)
string(SUBSTRING "${_old}" ${_to} -1 _after)
set(_new "${_before}\n${_table}${_after}")

if(_new STREQUAL _old)
    message(STATUS "${PAGE} is up to date")
elseif(CHECK)
    message(FATAL_ERROR "${PAGE} is not up to date. Build the target wiki-tables to write it again.")
else()
    file(WRITE "${PAGE}" "${_new}")
    message(STATUS "${PAGE} was written again")
endif()
