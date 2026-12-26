# Test

| Test | What it covers |
|---|---|
| `//runtime/test:runtime_test` | the wire-format layer on its own, reading and writing |
| `//runtime:wolaz_std_test` | that the runtime library also compiles as C++17 and as C++20, with `-Wall -Wextra -Werror -pedantic-errors` |
| `//test:example_test` | the generated decode API: messages encoded by stock protobuf, decoded by wolaz |
| `//test:road_testwork_decode` | `test/road_testwork.proto`: encoded by stock protobuf, decoded by wolaz and by stock protobuf |
| `//test:road_testwork_encode` | `test/road_testwork.proto`: encoded by wolaz, decoded by stock protobuf |
| `//test:cpp14_test` | the runtime and generated code compiled as C++14 with `-pedantic-errors`, decoding hand-written bytes and encoding them again |
| `//test:allocation_test` | that decoding, every field to every depth, and encoding, callbacks included, make no heap allocation, counted by replacing `operator new` and `malloc` |
| `//test:allocation_test_opt` | the same as `allocation_test`, compiled with `-O2` in every compilation mode |
| `//cmake:versions_test` | that the Wolaz and protobuf versions in the CMake build and `flake.nix` match `MODULE.bazel`'s |
| `//conformance:conformance_test` | Google's protobuf conformance suite, decoding with wolaz and encoding with stock protobuf |
| `//conformance:conformance_encode_test` | the same suite, decoding and encoding with wolaz |

All tests, including the conformance suite:

```sh
bazel test //...
```

The unit tests only:

```sh
bazel test //runtime/test:all //test:all
```

Everything except the conformance suite, which is the slowest target on a cold
build because it compiles the conformance runner from source:

```sh
bazel test --config=noconformance //...
```

Test output is shown automatically when a test fails (`--test_output=errors`
is set in `.bazelrc`). To see it for passing tests too:

```sh
bazel test --test_output=all //runtime/test:all //test:all
```
