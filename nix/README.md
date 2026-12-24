# Nix

`flake.nix` packages Wolaz for [Nix](https://nixos.org). It builds with the
[CMake build](../cmake/README.md), not Bazel.
It provides the plugin and the runtime as packages, an overlay, code generation
in a derivation, and a development shell.

## Packages

| Output | What it is |
|---|---|
| `packages.<system>.protoc-gen-wolaz` (also `default`) | The `protoc` plugin, built against nixpkgs' protobuf |
| `packages.<system>.wolaz` | The runtime library: `wolaz.hpp`, `libwolaz.a`, the CMake package and `wolaz.pc` |

```sh
nix build .#protoc-gen-wolaz
```

The packages are built without `-Werror`, so that new warnings from a newer
compiler or protobuf, in someone else's package set, do not break them.
`nix flake check` builds them with `-Werror` (`warningsAsErrors = true`), so
that new warnings show up there. To build with it yourself:
`pkgs.protoc-gen-wolaz.override { warningsAsErrors = true; }`.

The plugin is built against the package set's own protobuf, whatever version
that is: 30.2 in nixos-25.05. The Bazel build tests with protobuf 36.2, so the
CMake build prints a warning about the difference. The plugin's tests,
which generate code with it and run it, pass with 30.2.

## Using Wolaz in your own flake

Add the overlay to your package set:

```nix
{
  inputs.wolaz.url = "github:woven-by-toyota/wolaz-protobuf";

  outputs = { nixpkgs, wolaz, ... }:
    let
      pkgs = import nixpkgs {
        system = "x86_64-linux";
        overlays = [ wolaz.overlays.default ];
      };
    in {
      packages.x86_64-linux.default = pkgs.stdenv.mkDerivation {
        name = "my-app";
        src = ./.;
        nativeBuildInputs = [ pkgs.cmake pkgs.protobuf pkgs.protoc-gen-wolaz ];
        buildInputs = [ pkgs.wolaz ];
      };
    };
}
```

The overlay adds `wolaz`, `protoc-gen-wolaz` and `wolazGenerate`, built with
the package set's protobuf and compilers.

**In a CMake project**, as above, `find_package(wolaz)` and `wolaz_generate()`
work unchanged: they find `protoc` and the plugin on the `PATH`, from
`nativeBuildInputs`. See [cmake/README.md](../cmake/README.md).

**In any other build**, generate the headers with `wolazGenerate`, as a
derivation of their own:

```nix
road-protos = pkgs.wolazGenerate {
  name = "road-protos";
  src = ./proto;                   # the protoc -I directory
  protos = [ "maps/road.proto" ];  # relative to src; list every import too
};
```

This gives `${road-protos}/maps/road.wolaz.hpp`. Put `${road-protos}` on the
include path, and link the runtime, for example with `pkg-config --cflags
--libs wolaz`. The optional `importDirs` argument lists more `-I` directories,
relative to `src`; the default is `[ "." ]`.

## Cross-compiling

`protoc-gen-wolaz` goes in `nativeBuildInputs` and `wolaz` in `buildInputs`,
so in a cross-compiling package set nixpkgs builds the plugin for the build
machine and the runtime for the target, with nothing else to set.
`wolazGenerate` runs the build machine's `protoc` and plugin too. For example,
`pkgsCross.aarch64-multiplatform.wolaz` is the runtime for 64-bit ARM Linux.

## Development shell

```sh
nix develop
```

gives the tools for every build in this repository:

| Tool | Version in nixos-25.05 | For |
|---|---|---|
| `bazel`, which is bazelisk | the Bazel in `.bazelversion`, 8.8.1 | the Bazel build |
| `clang`, `clang++` | 18.1 | the Bazel build's default compiler |
| `clang-20`, `clang++-20` | 20.1 | `bazel test --config=clang20` |
| `gcc`, `g++` | 14.3 | `bazel test --config=gcc` |
| `cmake`, `ninja`, `pkg-config` | 3.31, 1.12 | the CMake build |
| `protoc` | 30.2 | the CMake build and `protoc` by hand |
| `python3` | 3.12 | the benchmark scripts |

In the shell, `clang` and `clang-20` are small wrappers for Bazel, which
compiles C++ with `clang` rather than `clang++`: nixpkgs' Clang finds the C++
standard library only when run as `clang++`, so the wrappers run `clang++`
for C++ sources and `clang` for everything else. The whole Bazel test suite
passes in the shell, with Clang 18, Clang 20 and GCC.

If a later nixpkgs no longer has Clang 18 or Clang 20, the shell uses the
package set's default Clang instead, which is newer, so it still works.

## Checks

```sh
nix flake check
```

builds and tests, for the current system:

| Check | What it checks |
|---|---|
| `protoc-gen-wolaz` | the plugin builds; its round trip test generates code from `test/road_testwork.proto` and runs it |
| `wolaz` | the runtime builds |
| `generated` | `wolazGenerate` generates `road_testwork.wolaz.hpp` |
| `generate-roundtrip` | a program built without CMake, from `wolazGenerate`'s header and the runtime's `wolaz.pc`, encodes and decodes a message |
| `cmake-consumer` | a CMake project builds and runs with `find_package(wolaz)` and `wolaz_generate()` |
| `libcxx-wolaz`, `libcxx-generate-roundtrip` | the runtime, and the round trip program, built with Clang and libc++ rather than libstdc++. libc++'s headers declare less than libstdc++'s, so a missing `#include` in Wolaz shows up here. |
| `cross-aarch64-wolaz`, `cross-aarch64-generate-roundtrip` | on x86_64-linux only: the runtime and the round trip program cross-compiled for 64-bit ARM Linux. Built, not run. |

The conformance suite is not run with Nix: it is Bazel-only.

## Notes

- `//cmake:versions_test`, a Bazel test, checks that the version in
  `flake.nix` matches `MODULE.bazel`.

