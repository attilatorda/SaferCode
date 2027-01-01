# Configure, build and run the project in this folder in an empty directory.
file(REMOVE_RECURSE "${DIR}")
file(MAKE_DIRECTORY "${DIR}")
set(ENV{PKG_CONFIG_PATH} "${PREFIX}/share/pkgconfig")
foreach(_step
    "${CMAKE_COMMAND};-S;${CMAKE_CURRENT_LIST_DIR};-B;${DIR};-G;${GENERATOR};-DCMAKE_C_COMPILER=${COMPILER};-DCMAKE_BUILD_TYPE=${CONFIG};-DCMAKE_PREFIX_PATH=${PREFIX};-DHOW=${HOW};-DWANTED_VERSION=${WANTED_VERSION};-DSAFERCODE_SOURCE=${SOURCE}"
    "${CMAKE_COMMAND};--build;${DIR};--config;${CONFIG}")
    execute_process(COMMAND ${_step} RESULT_VARIABLE _result OUTPUT_VARIABLE _output ERROR_VARIABLE _output)
    if(NOT _result EQUAL 0)
        message(FATAL_ERROR "${_step}\n${_output}")
    endif()
endforeach()
find_program(_app app PATHS "${DIR}" "${DIR}/${CONFIG}" NO_DEFAULT_PATH REQUIRED)
execute_process(COMMAND "${_app}" RESULT_VARIABLE _result OUTPUT_VARIABLE _output)
if(NOT _result EQUAL 0 OR NOT _output MATCHES "SaferCode ${WANTED_VERSION}")
    message(FATAL_ERROR "The program failed (${_result}): ${_output}")
endif()
