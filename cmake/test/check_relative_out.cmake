# Checks that wolaz_generate() put the header for a relative PROTOC_OUT_DIR
# at EXPECTED, in the binary directory, and created nothing at UNEXPECTED, in
# the source directory. Run by the wolaz_relative_out_location_test test.

if(NOT EXISTS "${EXPECTED}")
  message(FATAL_ERROR "Not generated: ${EXPECTED}")
endif()
if(EXISTS "${UNEXPECTED}")
  message(FATAL_ERROR "Created in the source tree: ${UNEXPECTED}")
endif()
message(STATUS "Generated at ${EXPECTED}")
