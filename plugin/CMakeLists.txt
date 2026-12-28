# protoc-gen-wolaz, the protoc plugin. See the top-level CMakeLists.txt.
#
# Uses an installed protobuf (find_package(protobuf CONFIG)) if there is one,
# and otherwise downloads protobuf ${WOLAZ_PROTOBUF_VERSION}, unless
# WOLAZ_LOCAL_DEPENDENCIES_ONLY is ON. WOLAZ_FETCH_PROTOBUF downloads it even
# if one is installed.

if(NOT TARGET protobuf::libprotoc)
  if(NOT WOLAZ_FETCH_PROTOBUF)
    find_package(protobuf CONFIG)
  endif()
  if(NOT TARGET protobuf::libprotoc AND NOT WOLAZ_LOCAL_DEPENDENCIES_ONLY)
    message(STATUS
            "Wolaz: downloading protobuf ${WOLAZ_PROTOBUF_VERSION} for the plugin")
    include(FetchContent)
    set(protobuf_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(protobuf_BUILD_CONFORMANCE OFF CACHE BOOL "" FORCE)
    set(protobuf_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(protobuf_BUILD_LIBPROTOC ON CACHE BOOL "" FORCE)
    set(protobuf_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
      protobuf
      URL "https://github.com/protocolbuffers/protobuf/releases/download/v${WOLAZ_PROTOBUF_VERSION}/protobuf-${WOLAZ_PROTOBUF_VERSION}.tar.gz"
      URL_HASH "SHA256=${WOLAZ_PROTOBUF_SHA256}")
    FetchContent_MakeAvailable(protobuf)
    # protobuf's own build adds its include directories to its directory
    # rather than to its targets, so a project that includes it with
    # FetchContent must add them itself.
    set(WOLAZ_FETCHED_PROTOBUF_INCLUDES
        "${protobuf_SOURCE_DIR}/src" "${protobuf_BINARY_DIR}/src"
        "${protobuf_SOURCE_DIR}/third_party/utf8_range")
  endif()
  if(NOT TARGET protobuf::libprotoc)
    message(FATAL_ERROR
            "protoc-gen-wolaz needs protobuf's libprotoc. Install protobuf "
            "${WOLAZ_PROTOBUF_VERSION} with its CMake package and point "
            "CMAKE_PREFIX_PATH at it, or turn WOLAZ_LOCAL_DEPENDENCIES_ONLY off "
            "to download it.")
  endif()
endif()

if(protobuf_VERSION AND NOT protobuf_VERSION VERSION_EQUAL WOLAZ_PROTOBUF_VERSION)
  message(WARNING
          "Wolaz: building the plugin against protobuf ${protobuf_VERSION}; "
          "Wolaz is tested with ${WOLAZ_PROTOBUF_VERSION}.")
endif()

add_executable(protoc-gen-wolaz main.cpp)
add_executable(wolaz::protoc-gen-wolaz ALIAS protoc-gen-wolaz)
target_link_libraries(protoc-gen-wolaz PRIVATE
  protobuf::libprotoc protobuf::libprotobuf absl::strings)
if(WOLAZ_FETCHED_PROTOBUF_INCLUDES)
  target_include_directories(protoc-gen-wolaz PRIVATE
                             ${WOLAZ_FETCHED_PROTOBUF_INCLUDES})
endif()
if(MSVC AND TARGET libprotobuf)
  # When protobuf is built in this build, its CMakeLists.txt sets
  # CMAKE_MSVC_RUNTIME_LIBRARY in its own directory (to the static runtime by
  # default). Match whatever runtime protobuf chose so the plugin links.
  get_target_property(_wolaz_protobuf_msvc_runtime libprotobuf
                      MSVC_RUNTIME_LIBRARY)
  if(_wolaz_protobuf_msvc_runtime)
    set_property(TARGET protoc-gen-wolaz
                 PROPERTY MSVC_RUNTIME_LIBRARY "${_wolaz_protobuf_msvc_runtime}")
  endif()
endif()
target_compile_features(protoc-gen-wolaz PRIVATE cxx_std_17)
# libprotoc's headers raise -Wunused-parameter, which we do not control.
target_compile_options(protoc-gen-wolaz PRIVATE ${WOLAZ_WARNING_FLAGS}
  $<$<CXX_COMPILER_ID:GNU,Clang>:-Wno-unused-parameter>)

if(WOLAZ_INSTALL)
  install(TARGETS protoc-gen-wolaz
          EXPORT wolaz-targets
          RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
endif()
