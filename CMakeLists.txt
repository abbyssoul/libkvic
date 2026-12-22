cmake_minimum_required(VERSION 3.15)
# A Conan build passes the version on the command line. Standalone builds can do the same.
set(KVIC_CORE_VERSION "0.1.0")
if(KVIC_VERSION)
  string(REGEX MATCH "^[0-9]+[.][0-9]+[.][0-9]+" KVIC_CORE_VERSION "${KVIC_VERSION}")
endif()
project(kvic VERSION "${KVIC_CORE_VERSION}"
  DESCRIPTION "Simple key-value parser and config library"
  LANGUAGES CXX
)

# With a plain cmake invocation the toolchain first loads during project().
if(NOT KVIC_VERSION)
  set(KVIC_VERSION "${PROJECT_VERSION}")
endif()

option(COVERAGE "Generate coverage data" OFF)
option(SANITIZE "Enable 'sanitize' compiler flag" OFF)
option(PROFILE "Enable profile information" OFF)
option(PKG_CONFIG "Enable installation of pkgconfig file" OFF)
option(KVIC_BUILD_TESTS "Build unit tests (requires GTest)" ON)
option(KVIC_BUILD_EXAMPLES "Build examples" ON)

option(KVIC_WITH_POSIX "Enable file mapping and descriptor input" ${UNIX})
if(KVIC_WITH_POSIX AND NOT UNIX)
  message(FATAL_ERROR "KVIC_WITH_POSIX requires a POSIX platform")
endif()
if(NOT KVIC_WITH_POSIX)
  set(KVIC_PC_DEFINES "-DKVIC_NO_POSIX")
endif()

# A shared library on Windows exports every symbol: the sources carry no export annotations.
set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)

# Include common compile flag
include(cmake/compile_flags.cmake)
include(GNUInstallDirs)

find_package(libsolace CONFIG REQUIRED)
find_package(libtextparse CONFIG REQUIRED)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

# Configure the project:
if(PKG_CONFIG)
  file(RELATIVE_PATH KVIC_PREFIX_RELATIVE "${CMAKE_INSTALL_FULL_LIBDIR}/pkgconfig" "${CMAKE_INSTALL_PREFIX}")
  configure_file(lib${PROJECT_NAME}.pc.in lib${PROJECT_NAME}.pc @ONLY)
endif()

# ---------------------------------
# Build project dependencies
# ---------------------------------
add_subdirectory(src)

# Test and example targets are EXCLUDE_FROM_ALL themselves. Their directories must not be: the Visual Studio
# generator leaves targets of an EXCLUDE_FROM_ALL directory out of the top-level solution, so
# `cmake --build --target test_kvic` can not find them.
if (KVIC_BUILD_TESTS)
  enable_testing()
  add_subdirectory(test)
endif()

if (KVIC_BUILD_EXAMPLES AND KVIC_WITH_POSIX)
  add_subdirectory(examples)
endif()

# Install include headers
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

# Install pkgconfig descriptor
if (PKG_CONFIG)
  install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lib${PROJECT_NAME}.pc
      DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
endif()

# ---------------------------------
# Show build configuration status:
# ---------------------------------
message(STATUS "BUILD_TYPE: ${CMAKE_BUILD_TYPE}")
message(STATUS "CXXFLAGS: ${CMAKE_CXX_FLAGS}")
message(STATUS "SANITIZE: ${SANITIZE}")
message(STATUS "COVERAGE: ${COVERAGE}")
