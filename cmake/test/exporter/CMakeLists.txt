# A library that uses wolaz_generate() and is installed and exported with
# install(EXPORT), for cmake/test/run_cmake_tests.sh. Its public header
# includes the generated header, so it installs that too. Uses an installed
# Wolaz (find_package), or Wolaz's sources (WOLAZ_SOURCE_DIR) with
# WOLAZ_INSTALL on, so that wolaz::runtime is exported as well.
# ../exporter-user uses the installed library.

cmake_minimum_required(VERSION 3.16...3.28)
project(road LANGUAGES CXX)

set(WOLAZ_SOURCE_DIR "" CACHE PATH "Wolaz's sources, or empty for find_package")
set(protos_root "${CMAKE_CURRENT_SOURCE_DIR}/../../..")
if(WOLAZ_SOURCE_DIR)
  set(WOLAZ_INSTALL ON CACHE BOOL "" FORCE)
  add_subdirectory("${WOLAZ_SOURCE_DIR}" wolaz)
  set(protos_root "${WOLAZ_SOURCE_DIR}")
else()
  find_package(protobuf CONFIG QUIET)
  find_package(wolaz CONFIG REQUIRED)
endif()

include(GNUInstallDirs)

add_library(road STATIC road.cpp)
add_library(road::road ALIAS road)
set(generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
wolaz_generate(
  TARGET road
  PROTOS "${protos_root}/test/road_testwork.proto"
  IMPORT_DIRS "${protos_root}"
  PROTOC_OUT_DIR "${generated}")
target_include_directories(road PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_compile_features(road PUBLIC cxx_std_14)

install(TARGETS road EXPORT road-targets
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(FILES include/road.hpp DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
# The generated header, which road.hpp includes, at the same relative path.
install(FILES "${generated}/test/road_testwork.wolaz.hpp"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/test")
install(EXPORT road-targets NAMESPACE road::
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/road")
install(FILES road-config.cmake DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/road")
