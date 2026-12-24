# CMake build for Wolaz, for projects that use CMake rather than Bazel.
#
# Bazel is the main build (see docs/DEVELOPMENT.md); this builds the parts a
# CMake project needs:
#
#   - wolaz::runtime, the runtime library that generated code uses. It has
#     no dependencies, so building it never needs protobuf.
#   - protoc-gen-wolaz, the protoc plugin, if WOLAZ_BUILD_PLUGIN is ON. It
#     links libprotoc.
#   - wolaz_generate(), in cmake/WolazGenerate.cmake, which runs the plugin
#     over .proto files.
#
# See cmake/README.md.

cmake_minimum_required(VERSION 3.16...3.28)

# Keep in step with MODULE.bazel; //cmake:versions_test checks.
project(wolaz VERSION 1.0.4 LANGUAGES CXX)
set(WOLAZ_PROTOBUF_VERSION "36.2")
# The SHA-256 of protobuf's release archive, which the plugin build downloads
# if no protobuf is installed, and the version it is for. Update all three
# together: //cmake:versions_test checks that the hash is for this version.
set(WOLAZ_PROTOBUF_SHA256_VERSION "36.2")
set(WOLAZ_PROTOBUF_SHA256
    "3d9642a662d10e68ebae5e53f14dcce5105684212d5078f8e0d47d1ab3ae6b64")

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(WOLAZ_IS_TOP_LEVEL ON)
else()
  set(WOLAZ_IS_TOP_LEVEL OFF)
endif()

option(WOLAZ_BUILD_PLUGIN "Build protoc-gen-wolaz, which needs protobuf" OFF)
option(WOLAZ_BUILD_TESTS "Build the tests" OFF)
option(WOLAZ_INSTALL "Install the runtime, the plugin and the CMake package"
       ${WOLAZ_IS_TOP_LEVEL})
option(WOLAZ_WARNINGS_AS_ERRORS "Build Wolaz's own code with -Werror" OFF)
option(WOLAZ_FETCH_PROTOBUF
       "Download protobuf for the plugin, even if one is installed" OFF)
option(WOLAZ_LOCAL_DEPENDENCIES_ONLY
       "Never download protobuf: it must be installed" OFF)

# The runtime is C++14 and works with any later standard.
if(CMAKE_CXX_STANDARD AND CMAKE_CXX_STANDARD LESS 14)
  message(FATAL_ERROR "Wolaz needs C++14 or later; CMAKE_CXX_STANDARD is "
                      "${CMAKE_CXX_STANDARD}")
endif()

# Warning flags for Wolaz's own targets, not for whatever includes them.
set(WOLAZ_WARNING_FLAGS)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  set(WOLAZ_WARNING_FLAGS -Wall -Wextra)
  if(WOLAZ_WARNINGS_AS_ERRORS)
    list(APPEND WOLAZ_WARNING_FLAGS -Werror)
  endif()
endif()

include(GNUInstallDirs)

add_subdirectory(runtime)

if(WOLAZ_BUILD_PLUGIN)
  add_subdirectory(plugin)
endif()

include(cmake/WolazGenerate.cmake)

if(WOLAZ_BUILD_TESTS)
  enable_testing()
  add_subdirectory(cmake/test)
endif()

if(WOLAZ_INSTALL)
  include(CMakePackageConfigHelpers)
  set(WOLAZ_CMAKE_DIR "${CMAKE_INSTALL_LIBDIR}/cmake/wolaz")

  install(EXPORT wolaz-targets
          NAMESPACE wolaz::
          DESTINATION "${WOLAZ_CMAKE_DIR}")
  configure_package_config_file(
    cmake/wolaz-config.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/wolaz-config.cmake"
    INSTALL_DESTINATION "${WOLAZ_CMAKE_DIR}")
  write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/wolaz-config-version.cmake"
    COMPATIBILITY SameMajorVersion)
  install(FILES
            "${CMAKE_CURRENT_BINARY_DIR}/wolaz-config.cmake"
            "${CMAKE_CURRENT_BINARY_DIR}/wolaz-config-version.cmake"
            cmake/WolazGenerate.cmake
          DESTINATION "${WOLAZ_CMAKE_DIR}")

  # For builds that use pkg-config rather than CMake.
  configure_file(cmake/wolaz.pc.in "${CMAKE_CURRENT_BINARY_DIR}/wolaz.pc"
                 @ONLY)
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/wolaz.pc"
          DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig")
endif()
