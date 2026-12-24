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
             "-DHAS_PLUGIN=${has_plugin}"
             "-DCONFIG=$<CONFIG>"
             -P "${CMAKE_CURRENT_SOURCE_DIR}/check_install.cmake")
endif()
