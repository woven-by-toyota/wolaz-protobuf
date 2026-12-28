# Installs the build in BUILD_DIR into a scratch prefix, and checks that the
# installed files are exactly those in GOLDEN. Lines in GOLDEN may use
# @LIBDIR@, @BINDIR@, @INCLUDEDIR@, @LIB_PREFIX@, @LIB_SUFFIX@, @EXE_SUFFIX@
# and @CONFIG@ (the build type, lower case, or `noconfig`); lines starting
# `plugin:` are expected only if HAS_PLUGIN. Run by the wolaz_install_test test.

# Without this, CMake expands "@VAR@" in quoted arguments (policy CMP0053).
cmake_minimum_required(VERSION 3.16)

if(CONFIG STREQUAL "")
  set(CONFIG noconfig)
endif()
string(TOLOWER "${CONFIG}" CONFIG)

file(REMOVE_RECURSE "${SCRATCH_DIR}")
set(config_args)
if(NOT CONFIG STREQUAL "noconfig")
  set(config_args --config "${CONFIG}")
endif()
execute_process(
  COMMAND "${CMAKE_COMMAND}" --install "${BUILD_DIR}" --prefix "${SCRATCH_DIR}"
          ${config_args}
  RESULT_VARIABLE result
  OUTPUT_QUIET)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "cmake --install failed: ${result}")
endif()

# Files only, as in GOLDEN. (That is GLOB_RECURSE's default; it is stated
# here so that nobody has to look it up.)
file(GLOB_RECURSE installed LIST_DIRECTORIES false
     RELATIVE "${SCRATCH_DIR}" "${SCRATCH_DIR}/*")
list(SORT installed)

file(STRINGS "${GOLDEN}" lines)
set(expected)
foreach(line IN LISTS lines)
  if(line STREQUAL "" OR line MATCHES "^#")
    continue()
  endif()
  if(line MATCHES "^plugin: *(.*)$")
    if(NOT HAS_PLUGIN)
      continue()
    endif()
    set(line "${CMAKE_MATCH_1}")
  endif()
  string(REPLACE "@LIBDIR@" "${LIBDIR}" line "${line}")
  string(REPLACE "@BINDIR@" "${BINDIR}" line "${line}")
  string(REPLACE "@INCLUDEDIR@" "${INCLUDEDIR}" line "${line}")
  string(REPLACE "@LIB_PREFIX@" "${LIB_PREFIX}" line "${line}")
  string(REPLACE "@LIB_SUFFIX@" "${LIB_SUFFIX}" line "${line}")
  string(REPLACE "@EXE_SUFFIX@" "${EXE_SUFFIX}" line "${line}")
  string(REPLACE "@CONFIG@" "${CONFIG}" line "${line}")
  list(APPEND expected "${line}")
endforeach()
list(SORT expected)

if(NOT installed STREQUAL expected)
  string(REPLACE ";" "\n  " installed_text "${installed}")
  string(REPLACE ";" "\n  " expected_text "${expected}")
  message(FATAL_ERROR
          "Installed files differ from ${GOLDEN}.\n"
          "Installed:\n  ${installed_text}\nExpected:\n  ${expected_text}")
endif()
message(STATUS "Installed files match ${GOLDEN}")
