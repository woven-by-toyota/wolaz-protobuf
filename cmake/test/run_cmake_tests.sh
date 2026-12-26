#!/usr/bin/env bash
# Tests the CMake build in every way a project uses it:
#
#   1. the runtime alone, with no protobuf, as C++14, C++17 and C++20;
#   2. the plugin, against an installed protobuf (PROTOBUF_PREFIX) or, if
#      that is not given, a downloaded one, with ctest and an install, and
#      again with wolaz_generate() running protoc itself rather than through
#      protobuf_generate(), and again with the Unix Makefiles generator,
#      which, unlike Ninja, does not create output directories itself;
#   3. a project using the installed Wolaz through find_package(wolaz);
#   4. a project using Wolaz's sources through add_subdirectory, with no
#      protobuf, protoc and the plugin given as WOLAZ_PROTOC and WOLAZ_PLUGIN,
#      the way a cross-compiling build for an embedded target does;
#   5. a library that uses wolaz_generate() and is installed and exported
#      with install(EXPORT), through find_package(wolaz) and through
#      add_subdirectory, and a project that uses the installed library.
#
#   cmake/test/run_cmake_tests.sh [BUILD_DIR]
#
# BUILD_DIR defaults to a new temporary directory. It must be outside the
# repository: a downloaded protobuf contains Bazel BUILD files, which Bazel
# would otherwise find. Needs cmake and ninja. Set PROTOBUF_PREFIX to an
# install of protobuf 36.2 (its lib/cmake/protobuf) to avoid downloading.

set -euo pipefail

source_dir=$(cd "$(dirname "$0")/../.." && pwd)
build_dir=${1:-$(mktemp -d)}
mkdir -p "$build_dir"
build_dir=$(cd "$build_dir" && pwd)
case "$build_dir/" in
  "$source_dir"/*)
    echo "BUILD_DIR must be outside the repository: $build_dir" >&2
    exit 1;;
esac

common=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DWOLAZ_WARNINGS_AS_ERRORS=ON)

step() { echo; echo "=== $*"; }

for std in 14 17 20; do
  step "runtime only, C++$std"
  cmake -S "$source_dir" -B "$build_dir/runtime-cxx$std" "${common[@]}" \
        -DWOLAZ_BUILD_TESTS=ON -DCMAKE_CXX_STANDARD=$std
  cmake --build "$build_dir/runtime-cxx$std"
  ctest --test-dir "$build_dir/runtime-cxx$std" --output-on-failure
done

step "plugin"
plugin_args=(-DWOLAZ_BUILD_PLUGIN=ON -DWOLAZ_BUILD_TESTS=ON
             -DCMAKE_INSTALL_PREFIX="$build_dir/install")
if [[ -n "${PROTOBUF_PREFIX:-}" ]]; then
  plugin_args+=(-DWOLAZ_LOCAL_DEPENDENCIES_ONLY=ON
                -DCMAKE_PREFIX_PATH="$PROTOBUF_PREFIX")
fi
cmake -S "$source_dir" -B "$build_dir/plugin" "${common[@]}" "${plugin_args[@]}"
cmake --build "$build_dir/plugin"
ctest --test-dir "$build_dir/plugin" --output-on-failure
cmake --install "$build_dir/plugin"

step "plugin, Unix Makefiles generator"
cmake -S "$source_dir" -B "$build_dir/plugin-makefiles" -G "Unix Makefiles" \
      -DCMAKE_BUILD_TYPE=Release -DWOLAZ_WARNINGS_AS_ERRORS=ON "${plugin_args[@]}"
cmake --build "$build_dir/plugin-makefiles" --parallel
ctest --test-dir "$build_dir/plugin-makefiles" --output-on-failure

step "plugin, wolaz_generate() without protobuf_generate()"
cmake -S "$source_dir" -B "$build_dir/plugin-own-protoc" "${common[@]}" \
      "${plugin_args[@]}" -D_WOLAZ_NO_PROTOBUF_GENERATE=ON
cmake --build "$build_dir/plugin-own-protoc"
ctest --test-dir "$build_dir/plugin-own-protoc" --output-on-failure

if [[ -n "${PROTOBUF_PREFIX:-}" ]]; then
  protoc="$PROTOBUF_PREFIX/bin/protoc"
else
  protoc=$(find "$build_dir/plugin" -name protoc -type f -perm -u+x | head -1)
fi
consumer="$source_dir/cmake/test/consumer"

step "find_package(wolaz)"
cmake -S "$consumer" -B "$build_dir/consumer-installed" -G Ninja \
      -DCMAKE_PREFIX_PATH="$build_dir/install" -DWOLAZ_PROTOC="$protoc"
cmake --build "$build_dir/consumer-installed"
ctest --test-dir "$build_dir/consumer-installed" --output-on-failure

step "add_subdirectory, no protobuf, host tools given"
cmake -S "$consumer" -B "$build_dir/consumer-cross" -G Ninja \
      -DWOLAZ_SOURCE_DIR="$source_dir" \
      -DWOLAZ_PROTOC="$protoc" \
      -DWOLAZ_PLUGIN="$build_dir/install/bin/protoc-gen-wolaz"
cmake --build "$build_dir/consumer-cross"
ctest --test-dir "$build_dir/consumer-cross" --output-on-failure

for how in find_package add_subdirectory; do
  step "a library exported with install(EXPORT), Wolaz through $how"
  exporter_args=(-DCMAKE_PREFIX_PATH="$build_dir/install"
                 -DCMAKE_INSTALL_PREFIX="$build_dir/road-$how")
  if [[ $how == add_subdirectory ]]; then
    exporter_args=(-DWOLAZ_SOURCE_DIR="$source_dir"
                   -DWOLAZ_PROTOC="$protoc"
                   -DWOLAZ_PLUGIN="$build_dir/install/bin/protoc-gen-wolaz"
                   -DCMAKE_INSTALL_PREFIX="$build_dir/road-$how")
  else
    exporter_args+=(-DWOLAZ_PROTOC="$protoc")
  fi
  cmake -S "$source_dir/cmake/test/exporter" -B "$build_dir/exporter-$how" \
        -G Ninja "${exporter_args[@]}"
  cmake --build "$build_dir/exporter-$how"
  cmake --install "$build_dir/exporter-$how"
  user_prefix="$build_dir/road-$how"
  [[ $how == find_package ]] && user_prefix="$user_prefix;$build_dir/install"
  cmake -S "$source_dir/cmake/test/exporter-user" -B "$build_dir/user-$how" \
        -G Ninja -DCMAKE_PREFIX_PATH="$user_prefix"
  cmake --build "$build_dir/user-$how"
  ctest --test-dir "$build_dir/user-$how" --output-on-failure
done

step "all CMake tests passed ($build_dir)"
