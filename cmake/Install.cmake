# The install target: headers, a CMake package and a pkg-config file. Nothing in
# them depends on the CPU, so everything goes to include/ and share/.
include(CMakePackageConfigHelpers)

set(_cmake_dir "${CMAKE_INSTALL_DATADIR}/cmake/SaferCode")

install(DIRECTORY include/ companion/include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/safercode"
    FILES_MATCHING PATTERN "*.h")
install(FILES LICENSE DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/safercode")

install(TARGETS safercode safercode_types EXPORT SaferCodeTargets)
install(EXPORT SaferCodeTargets NAMESPACE SaferCode:: DESTINATION "${_cmake_dir}")
configure_package_config_file(cmake/SaferCodeConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/SaferCodeConfig.cmake"
    INSTALL_DESTINATION "${_cmake_dir}")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/SaferCodeConfigVersion.cmake"
    COMPATIBILITY SameMajorVersion ARCH_INDEPENDENT)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/SaferCodeConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/SaferCodeConfigVersion.cmake"
    DESTINATION "${_cmake_dir}")

set(SC_PC_CFLAGS "")
set(SC_PC_LIBS "")
if(WIN32)
    set(SC_PC_CFLAGS " -D__USE_MINGW_ANSI_STDIO=1")
    set(SC_PC_LIBS "-lws2_32")
elseif(UNIX)
    set(SC_PC_CFLAGS " -pthread")
    set(SC_PC_LIBS "-pthread")
endif()
# Relative to the .pc file, so that the installed folder can be moved.
file(RELATIVE_PATH SC_PC_PREFIX
    "/prefix/${CMAKE_INSTALL_DATADIR}/pkgconfig" "/prefix")
configure_file(cmake/safercode.pc.in "${CMAKE_CURRENT_BINARY_DIR}/safercode.pc" @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/safercode.pc"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/pkgconfig")
