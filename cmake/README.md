# CMake

Wolaz's main build is Bazel ([docs/DEVELOPMENT.md](../docs/DEVELOPMENT.md)).
This CMake build is for projects that use CMake, as many embedded projects
do. It builds:

- **`wolaz::runtime`**, the runtime library that generated code uses. It has
  no dependencies, so building it never needs protobuf.
- **`protoc-gen-wolaz`**, the `protoc` plugin, with `WOLAZ_BUILD_PLUGIN=ON`.
  It links protobuf's `libprotoc`.
- **`wolaz_generate()`**, which runs the plugin over `.proto` files.

It needs CMake 3.16 or later, and was tested with CMake 3.28, GCC 13 and
Clang 18.

## Using the runtime

From Wolaz's sources:

```cmake
add_subdirectory(wolaz-protobuf)   # or FetchContent
target_link_libraries(my_app PRIVATE wolaz::runtime)
```

Or from an installed Wolaz:

```cmake
find_package(wolaz CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE wolaz::runtime)
```

The runtime requires C++14 or later (`cxx_std_14`). It is compiled with your
project's standard if that is newer.

A build that does not use CMake can use the installed `wolaz.pc` with
pkg-config, or compile `runtime/src/wolaz.cpp` with `runtime/include` on its
include path.

## Generating code

```cmake
add_executable(my_app main.cpp)
wolaz_generate(
  TARGET my_app
  PROTOS proto/road.proto
  IMPORT_DIRS proto)
```

This generates `road.wolaz.hpp` in the build directory, adds it to `my_app`'s
include path, and links `my_app` to `wolaz::runtime`. A `.proto` in a
subdirectory of an import directory, such as `proto/maps/road.proto`, gives
`maps/road.wolaz.hpp`, as `protoc` does. The generated code is header-only.

| Argument | Meaning |
|---|---|
| `TARGET` | An existing target, given the generated headers. Its other `target_link_libraries` calls must use a keyword, such as `PRIVATE`, because `wolaz_generate` uses `PUBLIC`. |
| `PROTOS` | The `.proto` files. List every one that is imported, too: `protoc` generates only the files named. |
| `IMPORT_DIRS` | `protoc -I` directories. Default: the current source directory. |
| `PROTOC_OUT_DIR` | Where to generate. Default: the current binary directory. A relative path is relative to the current binary directory. |
| `OUT_VAR` | A variable to set to the generated headers' paths. Either this or `TARGET` is required. |

`protoc` and the plugin run on the build machine. `wolaz_generate` finds them
in this order:

- **protoc:** the `WOLAZ_PROTOC` cache variable; the `protobuf::protoc` target,
  if the project has found protobuf; `protoc` on the `PATH`.
- **The plugin:** the `WOLAZ_PLUGIN` cache variable; the `protoc-gen-wolaz`
  target, if this build builds it; the installed `wolaz::protoc-gen-wolaz`,
  if `find_package(wolaz)` found it; `protoc-gen-wolaz` on the `PATH`.

If protobuf's CMake package is loaded, `wolaz_generate` uses its
`protobuf_generate()`. Otherwise it runs `protoc` itself, in the same way.

### A library that exports its targets

`wolaz_generate()` adds `PROTOC_OUT_DIR` to the target's include path only
while it builds (`$<BUILD_INTERFACE:...>`), so a library that uses it can be
installed with `install(EXPORT)`. If the library's own public headers include
the generated headers, it must also install them, at the same relative path,
and give its installed headers' directory as its `INSTALL_INTERFACE`:

```cmake
include(GNUInstallDirs)

add_library(road STATIC road.cpp)
wolaz_generate(
  TARGET road
  PROTOS proto/maps/road.proto
  IMPORT_DIRS proto
  PROTOC_OUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_include_directories(road PUBLIC
  "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
  "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")

install(TARGETS road EXPORT road-targets ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(FILES include/road.hpp DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/generated/maps/road.wolaz.hpp"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/maps")
install(EXPORT road-targets NAMESPACE road:: DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/road")
```

The exported library links `wolaz::runtime`, so its package config must find
Wolaz too, with `find_dependency(wolaz CONFIG)`. A project that includes Wolaz
with `add_subdirectory` instead must set `WOLAZ_INSTALL` to `ON`, which is
`OFF` by default there, so that `wolaz::runtime` is installed and exported
too; otherwise `install(EXPORT)` fails with "requires target "wolaz" that is
not in any export set". `test/exporter` is a complete example.

## Cross-compiling

The plugin runs on the build machine; the runtime and the generated code run
on the target. So build in two steps:

1. **For the build machine**, build and install the plugin:

   ```sh
   cmake -S wolaz-protobuf -B build-host -DWOLAZ_BUILD_PLUGIN=ON \
         -DCMAKE_INSTALL_PREFIX=$HOME/host-tools
   cmake --build build-host
   cmake --install build-host
   ```

2. **For the target**, with its toolchain file, point `wolaz_generate` at the
   build machine's tools:

   ```sh
   cmake -S my-project -B build-target \
         -DCMAKE_TOOLCHAIN_FILE=arm-none-eabi.cmake \
         -DWOLAZ_PROTOC=$HOME/host-tools/bin/protoc \
         -DWOLAZ_PLUGIN=$HOME/host-tools/bin/protoc-gen-wolaz
   ```

   The target build needs no protobuf at all.

## Building the plugin

With `WOLAZ_BUILD_PLUGIN=ON`, the plugin uses an installed protobuf, found with
`find_package(protobuf CONFIG)`; set `CMAKE_PREFIX_PATH` to its install
prefix. If there is none, it downloads and builds protobuf
`WOLAZ_PROTOBUF_VERSION` (36.2, the version the Bazel build uses), which takes
several minutes. The download is checked against `WOLAZ_PROTOBUF_SHA256` in
`CMakeLists.txt`; to change the protobuf version, update the version, the
checksum and `WOLAZ_PROTOBUF_SHA256_VERSION` together.

## Options

| Option | Default | Meaning |
|---|---|---|
| `WOLAZ_BUILD_PLUGIN` | `OFF` | Build `protoc-gen-wolaz`, which needs protobuf |
| `WOLAZ_BUILD_TESTS` | `OFF` | Build the tests, run with `ctest` |
| `WOLAZ_INSTALL` | `ON` for a top-level build, `OFF` under `add_subdirectory` | Install the runtime, the plugin and the CMake package |
| `WOLAZ_WARNINGS_AS_ERRORS` | `OFF` | Build Wolaz's own code with `-Werror` |
| `WOLAZ_FETCH_PROTOBUF` | `OFF` | Download protobuf for the plugin, even if one is installed |
| `WOLAZ_LOCAL_DEPENDENCIES_ONLY` | `OFF` | Never download protobuf: it must be installed |

## Installing

`cmake --install` installs `wolaz.hpp`, `libwolaz.a`, `protoc-gen-wolaz` if
it was built, the CMake package (`lib/cmake/wolaz`) and `wolaz.pc`.
`test/installed_files_golden.txt` lists them, and `wolaz_install_test` checks
the list.

## Tests

With `WOLAZ_BUILD_TESTS=ON`, `ctest` runs:

- `wolaz_roundtrip_test`, if the plugin is built: generates
  `test/road_testwork.proto`, encodes a message with Wolaz and decodes it
  again;
- `wolaz_outvar_test`, if the plugin is built: the same, with
  `wolaz_generate()`'s `OUT_VAR` form instead of `TARGET`;
- `wolaz_relative_out_test` and `wolaz_relative_out_location_test`, if the
  plugin is built: the same, with a relative `PROTOC_OUT_DIR`, and that the
  header was generated in the binary directory, not the source directory;
- `wolaz_install_test`: installs into a scratch directory and compares the
  files with `test/installed_files_golden.txt`.

`test/run_cmake_tests.sh` runs every way of using the CMake build: the runtime
alone as C++14, C++17 and C++20; the plugin, with `ctest` and an install, and
again with `wolaz_generate()` running `protoc` itself rather than through
`protobuf_generate()`, and again with the Unix Makefiles generator; a
project using the installed Wolaz through `find_package`; and a project using
Wolaz's sources with no protobuf, as a cross-compiling build does; and a
library that uses `wolaz_generate()`, exported with `install(EXPORT)` and
used by another project, with Wolaz through `find_package` and through
`add_subdirectory`. Set
`PROTOBUF_PREFIX` to an installed protobuf to avoid downloading it:

```sh
PROTOBUF_PREFIX=$HOME/protobuf-36.2 cmake/test/run_cmake_tests.sh /tmp/wolaz-cmake
```

The Bazel test `//cmake:versions_test` checks that the versions in
`CMakeLists.txt` match `MODULE.bazel`, including the version the protobuf
checksum is for. The other Bazel tests do not cover the
CMake build, so run `run_cmake_tests.sh` after changing it, or after adding,
removing or renaming runtime or plugin sources.
