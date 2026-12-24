#!/usr/bin/env bash
# Checks that the CMake build's versions match MODULE.bazel's: Wolaz's own,
# and the protobuf the plugin is built against.
set -euo pipefail

module="$1"
cmakelists="$2"

bazel_wolaz=$(sed -n '/^module(/,/^)/s/^ *version = "\([^"]*\)".*/\1/p' "$module")
bazel_protobuf=$(sed -n 's/^bazel_dep(name = "protobuf", version = "\([^"]*\)".*/\1/p' "$module")
cmake_wolaz=$(sed -n 's/^project(wolaz VERSION \([0-9.]*\).*/\1/p' "$cmakelists")
cmake_protobuf=$(sed -n 's/^set(WOLAZ_PROTOBUF_VERSION "\([^"]*\)").*/\1/p' "$cmakelists")

status=0
check() {
  if [[ -z "$2" || "$2" != "$3" ]]; then
    echo "$1: MODULE.bazel has '$2', CMakeLists.txt has '$3'" >&2
    status=1
  fi
}
check "Wolaz version" "$bazel_wolaz" "$cmake_wolaz"
check "protobuf version" "$bazel_protobuf" "$cmake_protobuf"
[[ $status -eq 0 ]] && echo "versions match: wolaz $cmake_wolaz, protobuf $cmake_protobuf"
exit $status
