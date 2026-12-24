#!/usr/bin/env bash
# Checks that the versions in the CMake build and flake.nix match
# MODULE.bazel's: Wolaz's own in both, and the protobuf the CMake build
# downloads for the plugin, and the version its checksum is for. (flake.nix
# uses nixpkgs' protobuf, so it has no protobuf version to check.)
set -euo pipefail

module="$1"
cmakelists="$2"
flake="$3"

bazel_wolaz=$(sed -n '/^module(/,/^)/s/^ *version = "\([^"]*\)".*/\1/p' "$module")
bazel_protobuf=$(sed -n 's/^bazel_dep(name = "protobuf", version = "\([^"]*\)".*/\1/p' "$module")
cmake_wolaz=$(sed -n 's/^project(wolaz VERSION \([0-9.]*\).*/\1/p' "$cmakelists")
cmake_protobuf=$(sed -n 's/^set(WOLAZ_PROTOBUF_VERSION "\([^"]*\)").*/\1/p' "$cmakelists")
cmake_protobuf_hash=$(sed -n 's/^set(WOLAZ_PROTOBUF_SHA256_VERSION "\([^"]*\)").*/\1/p' "$cmakelists")
flake_wolaz=$(sed -n 's/^ *version = "\([^"]*\)";.*/\1/p' "$flake")

status=0
check() {
  if [[ -z "$2" || "$2" != "$3" ]]; then
    echo "$1: MODULE.bazel has '$2', $4 has '$3'" >&2
    status=1
  fi
}
check "Wolaz version" "$bazel_wolaz" "$cmake_wolaz" CMakeLists.txt
check "Wolaz version" "$bazel_wolaz" "$flake_wolaz" flake.nix
check "protobuf version" "$bazel_protobuf" "$cmake_protobuf" CMakeLists.txt
check "protobuf checksum's version" "$bazel_protobuf" "$cmake_protobuf_hash" \
  "CMakeLists.txt (WOLAZ_PROTOBUF_SHA256_VERSION)"
[[ $status -eq 0 ]] && echo "versions match: wolaz $cmake_wolaz, protobuf $cmake_protobuf"
exit $status
