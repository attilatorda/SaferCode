# sc_add_executable(name source...)
# An executable that links SaferCode and is held to strict warnings.
function(sc_add_executable TARGET)
    add_executable(${TARGET} ${ARGN})
    target_link_libraries(${TARGET} PRIVATE safercode)
    if(CMAKE_C_COMPILER_ID STREQUAL "MSVC")
        target_compile_options(${TARGET} PRIVATE /W4 $<$<BOOL:${SAFERCODE_WERROR}>:/WX>)
    else()
        target_compile_options(${TARGET} PRIVATE
            -Wall -Wextra -Wshadow -Wconversion -Wpedantic -Wstrict-prototypes
            $<$<BOOL:${SAFERCODE_WERROR}>:-Werror>)
    endif()
    # Example code uses strcpy, fopen and friends; Microsoft's advice to use
    # non-portable replacements does not help here.
    if(WIN32)
        target_compile_definitions(${TARGET} PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()
endfunction()
