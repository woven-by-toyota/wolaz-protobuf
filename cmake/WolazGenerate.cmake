# wolaz_generate(): runs protoc-gen-wolaz over .proto files.
#
#   wolaz_generate(
#     TARGET my_app                  # an existing target, or OUT_VAR
#     PROTOS road.proto ...
#     [IMPORT_DIRS dir ...]          # protoc -I; default: this directory
#     [PROTOC_OUT_DIR dir]           # default, and base of a relative dir:
#                                    # this binary directory
#     [OUT_VAR var])                 # set to the generated headers
#
# For each foo.proto it generates foo.wolaz.hpp, under PROTOC_OUT_DIR at the
# .proto's path relative to its import directory, as protoc does. With
# TARGET, the headers are added to the target's sources, so that they are
# generated before it is compiled, PROTOC_OUT_DIR is added to its include
# path while it builds (BUILD_INTERFACE), and the target is linked to
# wolaz::runtime. The generated code is header-only. (target_link_libraries is called with PUBLIC, so the target's
# other target_link_libraries calls must use a keyword too.)
#
# protoc and the plugin run on the build machine. They are found, in order:
#
#   protoc:  WOLAZ_PROTOC; the protobuf::protoc target; protoc on the PATH.
#   plugin:  WOLAZ_PLUGIN; the protoc-gen-wolaz target, if this build builds
#            it (WOLAZ_BUILD_PLUGIN); the installed wolaz::protoc-gen-wolaz,
#            if find_package(wolaz) found one; protoc-gen-wolaz on the PATH.
#
# When cross-compiling, build and install the plugin with a build for the
# build machine first, and set WOLAZ_PROTOC and WOLAZ_PLUGIN in the build for
# the target. That build needs no protobuf.
#
# If protobuf's CMake package is loaded, this uses its protobuf_generate().
# Otherwise it runs protoc itself, the same way.

if(COMMAND wolaz_generate)
  return()
endif()

set(WOLAZ_PROTOC "" CACHE FILEPATH "protoc, for wolaz_generate()")
set(WOLAZ_PLUGIN "" CACHE FILEPATH "protoc-gen-wolaz, for wolaz_generate()")

function(_wolaz_find_tools protoc_var plugin_var plugin_dep_var)
  if(WOLAZ_PROTOC)
    set(protoc "${WOLAZ_PROTOC}")
  elseif(TARGET protobuf::protoc)
    set(protoc protobuf::protoc)
  else()
    find_program(_wolaz_protoc protoc)
    if(NOT _wolaz_protoc)
      message(FATAL_ERROR "wolaz_generate: no protoc. Set WOLAZ_PROTOC.")
    endif()
    set(protoc "${_wolaz_protoc}")
  endif()

  if(WOLAZ_PLUGIN)
    set(plugin "${WOLAZ_PLUGIN}")
    set(plugin_dep "${WOLAZ_PLUGIN}")
  elseif(TARGET protoc-gen-wolaz)
    set(plugin "$<TARGET_FILE:protoc-gen-wolaz>")
    set(plugin_dep protoc-gen-wolaz)
  elseif(TARGET wolaz::protoc-gen-wolaz)
    set(plugin "$<TARGET_FILE:wolaz::protoc-gen-wolaz>")
    set(plugin_dep "$<TARGET_FILE:wolaz::protoc-gen-wolaz>")
  else()
    find_program(_wolaz_plugin protoc-gen-wolaz)
    if(NOT _wolaz_plugin)
      message(FATAL_ERROR
              "wolaz_generate: no protoc-gen-wolaz. Set WOLAZ_PLUGIN, or build "
              "it with WOLAZ_BUILD_PLUGIN.")
    endif()
    set(plugin "${_wolaz_plugin}")
    set(plugin_dep "${_wolaz_plugin}")
  endif()

  set(${protoc_var} "${protoc}" PARENT_SCOPE)
  set(${plugin_var} "${plugin}" PARENT_SCOPE)
  set(${plugin_dep_var} "${plugin_dep}" PARENT_SCOPE)
endfunction()

function(wolaz_generate)
  cmake_parse_arguments(arg "" "TARGET;PROTOC_OUT_DIR;OUT_VAR"
                        "PROTOS;IMPORT_DIRS" ${ARGN})
  if(NOT arg_PROTOS)
    message(FATAL_ERROR "wolaz_generate: no PROTOS")
  endif()
  if(NOT arg_TARGET AND NOT arg_OUT_VAR)
    message(FATAL_ERROR "wolaz_generate: needs TARGET or OUT_VAR")
  endif()
  if(arg_TARGET AND NOT TARGET ${arg_TARGET})
    message(FATAL_ERROR "wolaz_generate: ${arg_TARGET} is not a target")
  endif()
  if(NOT arg_PROTOC_OUT_DIR)
    set(arg_PROTOC_OUT_DIR "${CMAKE_CURRENT_BINARY_DIR}")
  endif()
  # Generated files belong in the build tree, so a relative PROTOC_OUT_DIR is
  # relative to the current binary directory. Made absolute here, once, for
  # every use below: file(MAKE_DIRECTORY) would otherwise take it relative to
  # the source directory, and target include directories must be absolute.
  get_filename_component(arg_PROTOC_OUT_DIR "${arg_PROTOC_OUT_DIR}" ABSOLUTE
                         BASE_DIR "${CMAKE_CURRENT_BINARY_DIR}")
  if(NOT arg_IMPORT_DIRS)
    set(arg_IMPORT_DIRS "${CMAKE_CURRENT_SOURCE_DIR}")
  endif()

  _wolaz_find_tools(protoc plugin plugin_dep)

  set(import_dirs)
  set(import_args)
  foreach(dir IN LISTS arg_IMPORT_DIRS)
    get_filename_component(dir "${dir}" ABSOLUTE)
    list(APPEND import_dirs "${dir}")
    list(APPEND import_args -I "${dir}")
  endforeach()

  # The headers protoc will write: each .proto's path relative to the first
  # import directory that contains it.
  set(headers)
  set(proto_files)
  foreach(proto IN LISTS arg_PROTOS)
    get_filename_component(proto "${proto}" ABSOLUTE)
    list(APPEND proto_files "${proto}")
    set(relative "")
    foreach(dir IN LISTS import_dirs)
      file(RELATIVE_PATH candidate "${dir}" "${proto}")
      if(NOT candidate MATCHES "^\\.\\./" AND NOT IS_ABSOLUTE "${candidate}")
        set(relative "${candidate}")
        break()
      endif()
    endforeach()
    if(relative STREQUAL "")
      message(FATAL_ERROR
              "wolaz_generate: ${proto} is in none of the IMPORT_DIRS")
    endif()
    string(REGEX REPLACE "\\.proto$" ".wolaz.hpp" header "${relative}")
    list(APPEND headers "${arg_PROTOC_OUT_DIR}/${header}")
  endforeach()

  # protoc creates directories below its output directory, but not the
  # directory itself. Ninja creates it anyway, as the directory of a
  # command's outputs; the Makefile and Visual Studio generators do not.
  file(MAKE_DIRECTORY "${arg_PROTOC_OUT_DIR}")

  if(COMMAND protobuf_generate AND NOT _WOLAZ_NO_PROTOBUF_GENERATE)
    # protobuf_generate() needs a target or an output variable. Given a
    # target, it adds the headers to it itself. Without one, it is given a
    # variable of its own: OUT_VAR is set below, from `headers`, either way.
    if(arg_TARGET)
      set(target_args TARGET ${arg_TARGET})
    else()
      set(target_args OUT_VAR _wolaz_protobuf_generate_outputs)
    endif()
    protobuf_generate(
      ${target_args}
      LANGUAGE wolaz
      PLUGIN "protoc-gen-wolaz=${plugin}"
      GENERATE_EXTENSIONS .wolaz.hpp
      PROTOS ${proto_files}
      IMPORT_DIRS ${import_dirs}
      PROTOC_OUT_DIR "${arg_PROTOC_OUT_DIR}"
      PROTOC_EXE ${protoc}
      # protobuf_generate() does not depend on the plugin itself, so a
      # rebuilt plugin would not regenerate the headers without this.
      DEPENDENCIES ${plugin_dep})
  else()
    list(LENGTH proto_files count)
    math(EXPR last "${count} - 1")
    foreach(i RANGE ${last})
      list(GET proto_files ${i} proto)
      list(GET headers ${i} header)
      add_custom_command(
        OUTPUT "${header}"
        COMMAND ${protoc}
          "--plugin=protoc-gen-wolaz=${plugin}"
          "--wolaz_out=${arg_PROTOC_OUT_DIR}"
          ${import_args}
          "${proto}"
        DEPENDS "${proto}" ${plugin_dep}
        COMMENT "Generating Wolaz code for ${proto}"
        VERBATIM)
    endforeach()
    if(arg_TARGET)
      target_sources(${arg_TARGET} PRIVATE ${headers})
    endif()
  endif()

  if(arg_TARGET)
    # Only while building: PROTOC_OUT_DIR is usually in the build tree, which
    # an exported target must not refer to. A library whose installed headers
    # include the generated ones installs them itself; see cmake/README.md.
    target_include_directories(${arg_TARGET} PUBLIC
                               "$<BUILD_INTERFACE:${arg_PROTOC_OUT_DIR}>")
    if(TARGET wolaz::runtime)
      target_link_libraries(${arg_TARGET} PUBLIC wolaz::runtime)
    endif()
  endif()
  if(arg_OUT_VAR)
    set(${arg_OUT_VAR} ${headers} PARENT_SCOPE)
  endif()
endfunction()
