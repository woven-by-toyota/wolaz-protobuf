# Wolaz Protobuf Version History

## Unreleased changes

## v1.0.7

__2026-12-28__

- Fix: CMake, `wolaz_install_test` uses the platform's library and executable names so it passes on Windows *by James Brock*
- Fix: CMake, `protoc-gen-wolaz` matches protobuf's MSVC runtime library when protobuf is built in-tree *by James Brock*
- CI workflow cmake.yml

## v1.0.6

__2025-12-28__

- Fix: CMake, `wolaz_generate()` creates `PROTOC_OUT_DIR`, as the Makefile and Visual Studio generators need *by James Brock*
- Fix: CMake, a library that uses `wolaz_generate()` can be exported with `install(EXPORT)` *by James Brock*
- Fix: `allocation_test` passes when compiled with optimization *by James Brock*
- Fix: CMake, a relative `PROTOC_OUT_DIR` in `wolaz_generate()` is relative to the current binary directory *by James Brock*

## v1.0.5

__2026-12-25__

- Fix: `wolaz.hpp` includes `<ios>` for `std::streamsize`, so that it compiles with libc++ *by James Brock*

## v1.0.4

__2026-12-24__

- CMake build for the runtime library, the `protoc` plugin and code generation *by James Brock*
- `flake.nix` with the plugin and runtime as an overlay *by James Brock*

## v1.0.3

__2026-12-18__

- Add matched stock decode benchmark. *by Blaise Lengrand*
- Speed up validated packed varint decoding. *by Blaise Lengrand*

## v1.0.2

__2026-12-14__

- Change default development compiler from GCC to Clang. *by James Brock*
- Add `[[nonallocating]]` clang-20 attributes for static analysis during test
  compilation. *by James Brock*

## v1.0.1

__2026-12-13__

- Add Fleetbench benchmark suite. *by James Brock*
- Benchmark-guided performance improvements. *by James Brock*

## v1.0.0

__2026-11-29__

Initial version. *by James Brock*
