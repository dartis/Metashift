cmake_minimum_required(VERSION 4.0...4.4)

project(metashift
  VERSION 0.1.0
  DESCRIPTION "Reflection-driven serialization for C++26: JSON, MessagePack, TOML and YAML"
  LANGUAGES CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(GNUInstallDirs)
include(GenerateExportHeader)
include(MetashiftReflection)

# The library uses headers, not modules; skip dependency scanning in this directory tree.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_CXX_EXTENSIONS OFF)

option(METASHIFT_BUILD_TESTS "Build the test suite" ${PROJECT_IS_TOP_LEVEL})
option(METASHIFT_BUILD_EXAMPLES "Build the examples" ${PROJECT_IS_TOP_LEVEL})
option(METASHIFT_BUILD_DOCS "Add a 'docs' target that runs Doxygen" OFF)
option(METASHIFT_INSTALL "Generate install rules" ${PROJECT_IS_TOP_LEVEL})
option(METASHIFT_WARNINGS_AS_ERRORS "Treat warnings as errors when building metashift itself" OFF)

# ---- library -------------------------------------------------------------------------

add_library(metashift)
add_library(metashift::metashift ALIAS metashift)

target_sources(metashift
  PRIVATE
    src/base64.cpp
    src/convert.cpp
    src/error.cpp
    src/io.cpp
    src/json.cpp
    src/msgpack.cpp
    src/text.cpp
    src/text.hpp
    src/toml.cpp
    src/value.cpp
    src/yaml.cpp
  PUBLIC
    FILE_SET HEADERS
    BASE_DIRS include
    FILES
      include/metashift/annotations.hpp
      include/metashift/base64.hpp
      include/metashift/convert.hpp
      include/metashift/error.hpp
      include/metashift/io.hpp
      include/metashift/json.hpp
      include/metashift/msgpack.hpp
      include/metashift/metashift.hpp
      include/metashift/toml.hpp
      include/metashift/value.hpp
      include/metashift/yaml.hpp)

configure_file(cmake/version.hpp.in include/metashift/version.hpp @ONLY)
generate_export_header(metashift
  BASE_NAME METASHIFT
  EXPORT_FILE_NAME include/metashift/export.hpp)

target_sources(metashift
  PUBLIC
    FILE_SET generated_headers TYPE HEADERS
    BASE_DIRS "${CMAKE_CURRENT_BINARY_DIR}/include"
    FILES
      "${CMAKE_CURRENT_BINARY_DIR}/include/metashift/export.hpp"
      "${CMAKE_CURRENT_BINARY_DIR}/include/metashift/version.hpp")

get_target_property(metashift_type metashift TYPE)
if(metashift_type STREQUAL "STATIC_LIBRARY")
  target_compile_definitions(metashift PUBLIC METASHIFT_STATIC_DEFINE)
endif()

target_compile_features(metashift PUBLIC cxx_std_26)
metashift_enable_reflection(metashift)

set_target_properties(metashift PROPERTIES
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON
  POSITION_INDEPENDENT_CODE ON
  VERSION ${PROJECT_VERSION}
  SOVERSION ${PROJECT_VERSION_MAJOR}
  VERIFY_INTERFACE_HEADER_SETS ${PROJECT_IS_TOP_LEVEL})

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(metashift PRIVATE
    -Wall -Wextra -Wpedantic -Wconversion -Wshadow
    $<$<BOOL:${METASHIFT_WARNINGS_AS_ERRORS}>:-Werror>)
endif()

# ---- tests, examples, docs -----------------------------------------------------------

if(METASHIFT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if(METASHIFT_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()

if(METASHIFT_BUILD_DOCS)
  add_subdirectory(docs)
endif()

# ---- install -------------------------------------------------------------------------

if(METASHIFT_INSTALL)
  include(CMakePackageConfigHelpers)
  set(METASHIFT_CMAKE_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/metashift")

  install(TARGETS metashift
    EXPORT metashiftTargets
    RUNTIME COMPONENT metashift_runtime
    LIBRARY COMPONENT metashift_runtime NAMELINK_COMPONENT metashift_development
    ARCHIVE COMPONENT metashift_development
    FILE_SET HEADERS COMPONENT metashift_development
    FILE_SET generated_headers COMPONENT metashift_development)

  install(EXPORT metashiftTargets
    NAMESPACE metashift::
    DESTINATION "${METASHIFT_CMAKE_DIR}"
    COMPONENT metashift_development)

  configure_package_config_file(cmake/metashiftConfig.cmake.in metashiftConfig.cmake
    INSTALL_DESTINATION "${METASHIFT_CMAKE_DIR}")
  write_basic_package_version_file(metashiftConfigVersion.cmake COMPATIBILITY SameMinorVersion)
  install(FILES
      "${CMAKE_CURRENT_BINARY_DIR}/metashiftConfig.cmake"
      "${CMAKE_CURRENT_BINARY_DIR}/metashiftConfigVersion.cmake"
    DESTINATION "${METASHIFT_CMAKE_DIR}"
    COMPONENT metashift_development)

  # pkg-config file for build systems such as plain Make; relocatable through ${pcfiledir}.
  cmake_path(RELATIVE_PATH CMAKE_INSTALL_PREFIX
    BASE_DIRECTORY "${CMAKE_INSTALL_FULL_LIBDIR}/pkgconfig"
    OUTPUT_VARIABLE METASHIFT_PC_PREFIX)
  configure_file(cmake/metashift.pc.in metashift.pc @ONLY)
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/metashift.pc"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig"
    COMPONENT metashift_development)

  # BSL-1.0 requires the license text to accompany source copies, and the headers are source.
  install(FILES LICENSE
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/licenses/metashift"
    COMPONENT metashift_development)
endif()
