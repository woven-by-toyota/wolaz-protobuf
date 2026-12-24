# The runtime library generated code uses. See the top-level CMakeLists.txt.

add_library(wolaz STATIC src/wolaz.cpp)
add_library(wolaz::runtime ALIAS wolaz)
set_target_properties(wolaz PROPERTIES EXPORT_NAME runtime)

target_include_directories(wolaz PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)

# A minimum, not a cap: in a C++20 project the runtime is compiled as C++20.
target_compile_features(wolaz PUBLIC cxx_std_14)
target_compile_options(wolaz PRIVATE ${WOLAZ_WARNING_FLAGS})

if(WOLAZ_INSTALL)
  install(TARGETS wolaz
          EXPORT wolaz-targets
          ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
  install(FILES include/wolaz.hpp DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
endif()
