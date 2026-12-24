# A project that uses Wolaz, for cmake/test/run_cmake_tests.sh: either an
# installed Wolaz, through find_package(wolaz), or Wolaz's sources, through
# add_subdirectory (WOLAZ_SOURCE_DIR). Builds the same round trip test as
# the Wolaz build itself.

cmake_minimum_required(VERSION 3.16...3.28)
project(wolaz_consumer LANGUAGES CXX)

set(WOLAZ_SOURCE_DIR "" CACHE PATH "Wolaz's sources, or empty for find_package")

if(WOLAZ_SOURCE_DIR)
  add_subdirectory("${WOLAZ_SOURCE_DIR}" wolaz)
  set(protos_root "${WOLAZ_SOURCE_DIR}")
else()
  # protobuf's package, if there is one, provides protoc and
  # protobuf_generate(). Without it, set WOLAZ_PROTOC.
  find_package(protobuf CONFIG QUIET)
  find_package(wolaz CONFIG REQUIRED)
  set(protos_root "${CMAKE_CURRENT_SOURCE_DIR}/../../..")
endif()

add_executable(consumer "${protos_root}/cmake/test/roundtrip_test.cpp")
target_compile_features(consumer PRIVATE cxx_std_20)
wolaz_generate(
  TARGET consumer
  PROTOS "${protos_root}/test/road_testwork.proto"
  IMPORT_DIRS "${protos_root}")

enable_testing()
add_test(NAME consumer COMMAND consumer)
