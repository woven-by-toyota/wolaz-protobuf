# Tests for the CMake build (WOLAZ_BUILD_TESTS). Run with ctest.

# A round trip through generated code, if this build has the plugin.
if(TARGET protoc-gen-wolaz)
  add_executable(wolaz_roundtrip_test roundtrip_test.cpp)
  # IMPORT_DIRS is the repository root, so that the header is
  # test/road_testwork.wolaz.hpp, as in the Bazel build.
  wolaz_generate(
    TARGET wolaz_roundtrip_test
    PROTOS "${PROJECT_SOURCE_DIR}/test/road_testwork.proto"
    IMPORT_DIRS "${PROJECT_SOURCE_DIR}")
  target_compile_options(wolaz_roundtrip_test PRIVATE ${WOLAZ_WARNING_FLAGS})
  add_test(NAME wolaz_roundtrip_test COMMAND wolaz_roundtrip_test)

  # The same, with wolaz_generate()'s OUT_VAR form instead of TARGET: the
  # caller adds the headers to a target itself. Into a directory of its own,
  # so that the two do not both generate the same file.
  wolaz_generate(
    OUT_VAR outvar_headers
    PROTOS "${PROJECT_SOURCE_DIR}/test/road_testwork.proto"
    IMPORT_DIRS "${PROJECT_SOURCE_DIR}"
    PROTOC_OUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/outvar")
  add_executable(wolaz_outvar_test roundtrip_test.cpp ${outvar_headers})
  target_include_directories(wolaz_outvar_test PRIVATE
                             "${CMAKE_CURRENT_BINARY_DIR}/outvar")
  target_link_libraries(wolaz_outvar_test PRIVATE wolaz::runtime)
  target_compile_options(wolaz_outvar_test PRIVATE ${WOLAZ_WARNING_FLAGS})
  add_test(NAME wolaz_outvar_test COMMAND wolaz_outvar_test)

  # The same, with TARGET and a relative PROTOC_OUT_DIR, which is relative to
  # the current binary directory, and does not exist yet.
  add_executable(wolaz_relative_out_test roundtrip_test.cpp)
  wolaz_generate(
    TARGET wolaz_relative_out_test
    PROTOS "${PROJECT_SOURCE_DIR}/test/road_testwork.proto"
    IMPORT_DIRS "${PROJECT_SOURCE_DIR}"
    PROTOC_OUT_DIR relative_out)
  target_compile_options(wolaz_relative_out_test PRIVATE ${WOLAZ_WARNING_FLAGS})
  add_test(NAME wolaz_relative_out_test COMMAND wolaz_relative_out_test)
  # Generated into the binary directory, and nothing in the source tree.
  add_test(NAME wolaz_relative_out_location_test
           COMMAND "${CMAKE_COMMAND}"
             "-DEXPECTED=${CMAKE_CURRENT_BINARY_DIR}/relative_out/test/road_testwork.wolaz.hpp"
             "-DUNEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/relative_out"
             -P "${CMAKE_CURRENT_SOURCE_DIR}/check_relative_out.cmake")
endif()

# What `cmake --install` installs, against installed_files_golden.txt. Only
# for relative install directories: with absolute ones, as Nix gives, the
# files cannot be installed into a scratch prefix.
if(WOLAZ_INSTALL
   AND NOT IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}"
   AND NOT IS_ABSOLUTE "${CMAKE_INSTALL_BINDIR}"
   AND NOT IS_ABSOLUTE "${CMAKE_INSTALL_INCLUDEDIR}")
  if(TARGET protoc-gen-wolaz)
    set(has_plugin ON)
  else()
    set(has_plugin OFF)
  endif()
  add_test(NAME wolaz_install_test
           COMMAND "${CMAKE_COMMAND}"
             "-DBUILD_DIR=${PROJECT_BINARY_DIR}"
             "-DSCRATCH_DIR=${CMAKE_CURRENT_BINARY_DIR}/install_test"
             "-DGOLDEN=${CMAKE_CURRENT_SOURCE_DIR}/installed_files_golden.txt"
             "-DLIBDIR=${CMAKE_INSTALL_LIBDIR}"
             "-DBINDIR=${CMAKE_INSTALL_BINDIR}"
             "-DINCLUDEDIR=${CMAKE_INSTALL_INCLUDEDIR}"
             "-DLIB_PREFIX=${CMAKE_STATIC_LIBRARY_PREFIX}"
             "-DLIB_SUFFIX=${CMAKE_STATIC_LIBRARY_SUFFIX}"
             "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
             "-DHAS_PLUGIN=${has_plugin}"
             "-DCONFIG=$<CONFIG>"
             -P "${CMAKE_CURRENT_SOURCE_DIR}/check_install.cmake")
endif()
