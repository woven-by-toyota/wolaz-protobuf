# Development

Wolaz builds with [Bazel](https://bazel.build/), using the same layout and
conventions as Google's protobuf repository.

## Project Goals

Wolaz can encode and decode Protobuf with zero dynamic allocation, and
constant-size stack allocation.

“constant-size stack allocation” means that when Wolaz decodes a message
type `M`, it will always use the same amount of stack memory, independent
of the wire-encoded byte-length of `M`. And same for encoding.

Wolaz user-facing API is strongly type-safe. User mistakes tend to cause
compile-time type errors instead of encoding and decoding errors.

Wolaz user-facing API is wieldy. It is as easy to use the Wolaz lazy views of
message data as it is to use the dynamically allocated message data of stock
Protobuf.

## Requirements

- **Bazel**, via the host's `bazel` (bazelisk). Bazelisk reads `.bazelversion`
  and fetches that exact release, currently **8.8.1**. Bazel 9 does not work:
  the `compile_commands.json` extractor still calls `native.py_binary`, which
  Bazel 9 removed.
- **A host C++ compiler.** Bazel auto-detects it; GCC (`/usr/bin/gcc`) is what
  is tested.

Everything else — protobuf 36.2, `protoc`, abseil, the conformance test
runner — comes from the Bazel Central Registry and is built from source by
Bazel. Nothing needs to be installed system-wide.

```sh
bazel --version        # bazel 8.8.1
```

The first build compiles protobuf and abseil and takes a few minutes. Later
builds are incremental.

## Build

Everything:

```sh
bazel build //...
```

Individual pieces:

The runtime library:

```sh
bazel build //runtime:wolaz
```

The protoc plugin:

```sh
bazel build //plugin:protoc-gen-wolaz
```

The conformance testee:

```sh
bazel build //conformance:wolaz_conformer
```

Outputs land under `bazel-bin/`:

| Target | Output |
|---|---|
| `//runtime:wolaz` | `bazel-bin/runtime/libwolaz.a` |
| `//plugin:protoc-gen-wolaz` | `bazel-bin/plugin/protoc-gen-wolaz` |
| `//conformance:wolaz_conformer` | `bazel-bin/conformance/wolaz_conformer` |

Optimised or debug builds:

```sh
bazel build --config=opt //...
```

```sh
bazel build --config=dbg //...
```

## Test

All tests, including the conformance suite:

```sh
bazel test //...
```

| Test | What it covers |
|---|---|
| `//runtime/test:runtime_test` | the wire-format layer on its own, reading and writing |
| `//test:example_test` | the generated decode API: messages encoded by stock protobuf, decoded by wolaz |
| `//test:road_testwork_decode` | `test/road_testwork.proto`: encoded by stock protobuf, decoded by wolaz and by stock protobuf |
| `//test:road_testwork_encode` | `test/road_testwork.proto`: encoded by wolaz, decoded by stock protobuf |
| `//test:cpp14_test` | the runtime and generated code compiled as C++14 with `-pedantic-errors`, decoding hand-written bytes and encoding them again |
| `//conformance:conformance_test` | Google's protobuf conformance suite, decoding with wolaz and encoding with stock protobuf |
| `//conformance:conformance_encode_test` | the same suite, decoding and encoding with wolaz |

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

## Conformance

### Through Bazel

```sh
bazel test //conformance:conformance_test
```

```sh
bazel test //conformance:conformance_encode_test
```

The first runs the suite against `wolaz_conformer`, which encodes its
responses with stock protobuf; the second against `wolaz_encode_conformer`,
which encodes them with wolaz. See `conformance/README.md`.

These use protobuf's own `conformance_test` macro. Its runner script always
passes `--enforce_recommended`, and the target adds
`--maximum_edition 2023` and `--failure_list conformance/failure_list_wolaz.txt`.

Bazel only prints PASSED or FAILED. The suite's own summary is in the test log:

```sh
grep "CONFORMANCE SUITE" bazel-testlogs/conformance/conformance_test/test.log
```

Expected:

```
CONFORMANCE SUITE PASSED: 2816 successes, 2816 skipped, 17 expected failures, 0 unexpected failures.
CONFORMANCE SUITE PASSED: 0 successes, 909 skipped, 0 expected failures, 0 unexpected failures.
```

The first line is the binary and JSON suite; the second is the text-format
suite, which wolaz skips entirely. See `conformance/README.md` for how the
testee works (wolaz decodes, stock protobuf encodes the response), what is
skipped, and why the seventeen expected failures fail: wolaz does not preserve
unknown fields, and has no extensions.

Bazel caches test results. To force the suite to run again with nothing
changed:

```sh
bazel test --cache_test_results=no //conformance:conformance_test
```

### By hand

Build the runner and the testee, then run the runner directly. This prints the
per-test failure details that Bazel keeps in the log.

```sh
bazel build @com_google_protobuf//conformance:conformance_test_runner //conformance:wolaz_conformer
```

```sh
bazel-bin/external/protobuf+/conformance/conformance_test_runner \
    --enforce_recommended \
    --maximum_edition 2023 \
    --failure_list conformance/failure_list_wolaz.txt \
    bazel-bin/conformance/wolaz_conformer
```

Drop `--failure_list` to see the seventeen known failures reported as unexpected.

Other useful runner flags:

| Flag | Effect |
|---|---|
| `--test <name>` | run a single test, e.g. `--test Required.Proto3.ProtobufInput.ValidDataOneof.MESSAGE.Merge.ProtobufOutput` |
| `--debug` | print each request and response for the tests that run |
| `--output_dir <dir>` | where to write `failing_tests.txt`, the list of failing test names |

Without `--output_dir`, the runner tries to write `/failing_tests.txt` and
reports `Failed to open file`. That message is harmless, but pass
`--output_dir .` if you want the list.

For comparison, protobuf's own C++ implementation running the same suite, with
protobuf's own failure lists:

```sh
bazel build @com_google_protobuf//conformance:conformance_test_runner @com_google_protobuf//conformance:conformance_cpp
```

```sh
bazel-bin/external/protobuf+/conformance/conformance_test_runner \
    --enforce_recommended --maximum_edition 2023 \
    --failure_list "$(bazel info output_base)/external/protobuf+/conformance/failure_list_cpp.txt" \
    --text_format_failure_list "$(bazel info output_base)/external/protobuf+/conformance/text_format_failure_list_cpp.txt" \
    bazel-bin/external/protobuf+/conformance/conformance_cpp
```

That reports 5545 successes and 104 expected failures. It runs the JSON and
text-format tests that wolaz skips.

## Warnings

wolaz's own code is built with `-Wall -Wextra -Werror` (see
`bazel/copts.bzl`), so any warning fails the build. The flags are applied per
target, so they cover wolaz's code but not protobuf's or abseil's sources.

## Sanitizers

Same configuration names as protobuf's `.bazelrc`:

AddressSanitizer:

```sh
bazel test --config=asan //...
```

UndefinedBehaviorSanitizer:

```sh
bazel test --config=ubsan //...
```

ThreadSanitizer:

```sh
bazel test --config=tsan //...
```

All three run the full conformance suite with the testee instrumented.

Each sanitizer builds into its own output directory, such as
`bazel-out/k8-dbg-asan`, so switching between configs reuses earlier builds
rather than recompiling. Bazel still prints `Build options ... have changed,
discarding analysis cache` when you switch, because the options differ by
design; re-analysis takes a few seconds.

Limitations with the GCC toolchain:

- **ubsan instruments wolaz's own sources only** (`runtime/`,
  `conformance/` and `test/`). Under GCC, `-fsanitize=undefined` breaks the compile of
  abseil's hash containers, so protobuf and abseil are built without it. The
  runtime library is linked into every binary, so it is still checked.
- **tsan runs tests with ASLR disabled** (`setarch -R`). On recent kernels,
  TSan otherwise aborts at startup with `unexpected memory mapping`.
- **There is no msan config.** MemorySanitizer only exists in Clang.

## compile_commands.json

For clangd and any other tool that reads a compilation database:

```sh
bazel run //:refresh_compile_commands
```

This writes `compile_commands.json` at the workspace root. It covers the
runtime, both tests, the plugin and the conformer. The target list is in the
root `BUILD.bazel`; it is explicit rather than `//...` so that refreshing does
not also index the conformance runner.

Run `bazel build //...` first so that the generated `.wolaz.hpp` headers exist
on disk. clangd then resolves includes such as
`#include "google/protobuf/test_messages_proto3.wolaz.hpp"` the same way the
compiler does.

Re-run the refresh whenever you add files or change `deps`.

`.bazelrc` disables Bazel's `parse_headers` feature, because the extractor
cannot handle the header-only syntax-check actions it creates. This only skips
those extra checks; it does not change what is compiled.

## Generating code

### In a Bazel build

```python
load("@com_google_protobuf//bazel:proto_library.bzl", "proto_library")
load("@rules_cc//cc:cc_binary.bzl", "cc_binary")
load("//bazel:wolaz_proto_library.bzl", "wolaz_proto_library")

proto_library(
    name = "msample_proto",
    srcs = ["msample.proto"],
)

wolaz_proto_library(
    name = "msample_wolaz_proto",
    deps = [":msample_proto"],
)

cc_binary(
    name = "app",
    srcs = ["app.cc"],
    deps = [":msample_wolaz_proto"],  # generated headers and the runtime
)
```

`wolaz_proto_library` provides a `CcInfo`, so a `cc_library` or `cc_binary`
can depend on it directly and gets both the generated headers and
`//runtime:wolaz`. Headers are generated for every proto in the transitive
closure of `deps`, because each generated header includes the generated headers
of its imports.

The rule wraps an aspect, the same structure protobuf uses for
`upb_proto_library`; see `bazel/private/wolaz_proto_library_internal.bzl`.

To see the headers generated for a target:

```sh
bazel build //test:example_wolaz_proto
```

```sh
cat bazel-bin/test/example.wolaz.hpp
```

### With protoc by hand

```sh
bazel build @com_google_protobuf//:protoc //plugin:protoc-gen-wolaz
```

```sh
bazel-bin/external/protobuf+/protoc \
    --plugin=protoc-gen-wolaz=bazel-bin/plugin/protoc-gen-wolaz \
    -I"$(bazel info output_base)/external/protobuf+/src" \
    --wolaz_out=/tmp/out \
    google/protobuf/timestamp.proto
```

The `-I` path is where Bazel keeps protobuf's sources, including the
well-known types. `protoc` only generates code for the files named on the
command line, so list every transitive import as well. The Bazel rule handles
this for you.

## Inspecting the build

All targets:

```sh
bazel query //...
```

What the conformer pulls in:

```sh
bazel query 'deps(//conformance:wolaz_conformer)'
```

The protoc-gen-wolaz invocations:

```sh
bazel aquery 'mnemonic(GenWolazProto, deps(//conformance:wolaz_conformer))'
```

## Cleaning

Remove build outputs:

```sh
bazel clean
```

Also remove fetched dependencies:

```sh
bazel clean --expunge
```

## Layout

| Path | Contents |
|---|---|
| `MODULE.bazel` | module dependencies (protobuf, abseil, rules_cc, …) |
| `.bazelrc` | C++17 default, sanitizer and `noconformance` configs |
| `.bazelversion` | the Bazel release bazelisk uses |
| `BUILD.bazel` | `refresh_compile_commands` |
| `bazel/` | `wolaz_proto_library`, the aspect behind it, shared copts |
| `runtime/` | the library users include; see `runtime/README.md` |
| `runtime/test/` | `runtime_test` |
| `test/` | `example_test`, `road_testwork_decode`, `road_testwork_encode` and `cpp14_test`, with the `.proto` files they use |
| `docs/` | user documentation: `ENCODE.md` |
| `plugin/` | `protoc-gen-wolaz` and its `proto_lang_toolchain`; see `plugin/README.md` |
| `conformance/` | the two conformance testees and their failure lists; see `conformance/README.md` |
| `benchmark/` | encode and decode benchmarks against stock protobuf; see `benchmark/README.md` |


## Notes on Decoding

### How fields are found

wolaz doesn't copy repeated fields or submessages out of the input. A
`subrange` (repeated field) or `lazy` (submessage field) holds a view of the
input and reads the field from it when asked. This section explains how much
of the input that view covers, and why.

#### The problem

The [encoding guide](https://protobuf.dev/programming-guides/encoding/)
lets a field's records appear anywhere in its message:

- **Repeated fields.** "Records for `e` do not need to appear consecutively,
  and can be interleaved with other fields". A packable field may also arrive
  packed, unpacked, or as several packed records, and parsers must accept
  every mix.
- **Singular message fields** ("Last One Wins"). The field may appear more
  than once, and the occurrences merge. That merge is recursive, and for a
  repeated field inside it, it means concatenating.

Stock encoders write each field's records together, but concatenating two
encoded messages, which the spec defines as merging them, interleaves them.
So a reader that has only the message bytes has to scan the whole message to
be sure it has found every record of a field.

#### What parse() records

A generated `parse()` already walks every record of its message once, to
validate it. As it goes, it fills in a `wolaz::field_span` for each repeated
or submessage field, which records:

- where the field's first record starts (the position of its tag),
- where its last record ends,
- how many records it had,
- how many elements they held: one per unpacked record, and the count of
  each packed run, which `wolaz::count_packed` finds while validating the run.

`count_packed` validates a packed run without decoding its elements. A run
of fixed-width elements is valid exactly when its length is a multiple of 4
or 8, so that check is O(1). A run of varints is checked, and counted, from
each byte's continuation bit, in a loop with no branches on the data. The
elements are decoded later, once, if the caller iterates the field.

These are four `std::size_t` values on the stack of `parse()`, so nothing is
allocated. After the walk, `parse()` builds each field from its span:

- **A repeated field** gets a `subrange` of just the span,
  `[first record start, last record end)`, and the span's element count.
  Iterating reads only that part of the message, and `size()` returns the
  count without reading anything.
- **A singular message field that occurred once**, which is nearly always,
  gets a `lazy` holding only that occurrence's body.
  `for_each_occurrence` calls its function on that body directly, without
  walking anything.
- **A singular message field that occurred more than once** gets a `lazy`
  holding the span of all its occurrences, plus the final one for `get()`.
  `for_each_occurrence` walks only that span.

#### Why this is correct

The span starts at a record's tag and ends at the end of a record, so it is a
well-formed run of records that can be read like a message. Every record of
the field lies inside it. Any records of other fields inside it are skipped,
exactly as when scanning the whole message. So the iterator and
`for_each_occurrence` see the same records, in the same order.

`parse()` has already validated every record in the span, so reading a
parsed field cannot fail partway through.

For the element count to equal what iteration yields, `parse()` and the
readers must agree on which records count. A record with the field's number
but a wire type the field cannot have, such as `I32` for an `int32` field, is
treated by `parse()` like an undeclared field: it is skipped and not counted.
The subrange iterator and `for_each_occurrence` skip it too.

## Notes on Encoding

The encoder in the builder style below: generated
`encode::M` classes, `wolaz::encode()`, and the guess-and-`memmove`
LEN prefixes, with guesses kept in each encoder class's `encoder_context`:
on the stack for `wolaz::encode()`, or owned by the caller for
`wolaz::internal_encode()`. See
[docs/ENCODE.md](docs/ENCODE.md) for how to use it. The notes below are the
design discussion that led to it.

For each message, Wolaz generates a decoding C++ struct type and an encoding C++ class type.
In stock Protobuf, only one class type is generated and it can be used for both decoding and encoding.

From the example `road_testwork.proto`, 

### Repeated Fields

1. We want to declaratively specify the data.

   We can do this with the `f_add(value)` encoding API.

   ```c++
   wolaz::Encode(RoadSection{
       .name = "name"
       .parts = [
           RoadPart{
               .part = RoadStop {
                   .name = 1 
               }
           },
           RoadPart{
               .part = RoadLane {
                   .lanes_next = [1,2,3]
               }
           }
       ]
   });
   ```

2. We want to be able to specify the data with begin-end iterator pair from a transformed list.

   For this style, Wolaz provides a `filter_transform_view` which can be used to turn a function
   into a non-owning, borrowed begin-end range.

   Wolaz provides a minimal implementation of a C++14 type-erasing `function_ref`.
   The `function_ref` is used internally by
   `filter_transform_view`.

   ```c++
   wolaz::Encode(RoadSection{
       .name = "name",
       .parts = filter_transform({{1,2,3},{4,5,6}}, [](span<int>& lanes) {
           return RoadPart {
               .part = RoadLane{
                   .lanes_next = lanes
               }
           };
       })
   });
   ```

3. We want to be able declare heterogeneous data with HALO generators.
   But this is too hard with C++14 so we won't do it.

   ```c++
   wolaz::Encode(RoadSection{
       .name = "name",
       .parts = []() -> std::generator<RoadPart> {
           co_yield RoadPart {
               .part = RoadStop {
                   .name = "S1"
               }
           };
           co_yield RoadPart {
               .part = RoadLane {
                   .lanes_next = [1,2,3]
               }
           };
       }();
   });
   ```
   
   Instead the encoding API has the `f_add(value)` methods which allows us to provide the same convenience
   for heterogeneous repeated non-packed field types, without HALO generators.

### LEN types

Each [LEN](https://protobuf.dev/programming-guides/encoding/#structure) field must be prefixed with a VARINT
encoding of the byte-length of the LEN. The VARINT is itself variable byte-length. Therefore we must know the
byte-length of the value of the LEN before we begin writing it to the output buffer. Stock Google Protobuf
solves this with a 2-pass algorithm which caches LEN byte-length calculations.

Wolaz cannot cache byte-length calculations for each LEN because that would require dynamic memory. Without caching,
encoding would be _O(N×D)_ where N is the size of the message and D is the maximum nesting depth.
Instead Wolaz takes a 1-pass heuristic approach: Wolaz guesses the length of the LEN and reserves space for the
prefix VARINT in the output buffer and then writes the LEN to the output buffer and calculates the byte-length.
If the guess was wrong, then Wolaz will `std::memmove` the written LEN to the correct buffer position.
Then Wolaz will write the prefix VARINT length. Wolaz caches the byte-length of each LEN message field in
a cache the caller owns: an encoder context object passed to `internal_encode`, which the caller keeps per stream,
so that it will guess the same byte-length for the next LEN message field. Wrong guesses are also _O(N×D)_ in the worst case.
Wolaz will always guess byte-length no greater than the remaining buffer size.

Each generated encoder class `encode::M` has its own `encoder_context` struct:
a `wolaz::len_width` (one byte) for each of M's LEN fields, and a member
holding the `encoder_context` of each submessage field's message. Encoding a
submessage passes that member to the submessage's encoder, so the context
mirrors the shape of the message, its size is fixed at compile time, and
there is no limit on how many fields it can hold. Messages that refer to
each other in a cycle (including a message with a field of its own type)
cannot hold each other's contexts by value, so the cycle shares one context
type, defined by its first message: the guesses for every LEN field in the
cycle, plus the contexts of submessages outside it. A recursive field passes
on the context it was given, so every level of the recursion shares one guess
per field.

Not every LEN field needs a guess:

- Strings and bytes have a known length up front.
- Packed fixed-width fields are count × 4 or 8.
- Only submessages, maps and packed varint fields are hard.

### LEN types future work

Protobuf allows for “denormalized” non-minimal wire formats for the LEN
byte-length varints. So we could have a different version of the encoder that
allows encoding in 1-pass with no guessing and no `std::memmove`, but with
a larger encoding size, by zero-padding the varints.
The stock Go implementation does something like this.
https://protobuf.dev/reference/go/size/#non-minimal

Another possible approach for LEN types is that we could add byte-length user
hints to the public user API.

## AUTOSAR C++14

The runtime and the generated code attempt to follow the AUTOSAR C++14
guidelines (AP Release 19-03). If your organization uses Wolaz then you
should audit Wolaz for compliance with your organization’s standards.

Wolaz helps comply with rule **A18-5-7** because it never performs 
any dynamic allocation.

Wolaz deviates from these rules:

| Rule | Where | Why |
|---|---|---|
| M6-6-5, single point of exit | throughout | Project-wide deviation. Functions return early on error. |
| M3-9-3, floating-point bit representation | `bits_to_float`, `bits_to_double`, `float_to_bits`, `double_to_bits` | Decoding `float` and `double` means reinterpreting their IEEE 754 bits (A0-4-1), which is done with `std::memcpy`. |
| A7-2-1, enum values outside the enumerators | `codec::enum_` | Protobuf enums are open: a value with no enumerator must still be returned. `<Enum>_IsValid()` tells the caller. |
| M5-0-11, M5-0-12, plain `char` for byte data | `string_view`, `cursor` | The wire format is viewed in `char` buffers, so that a `std::string` can be decoded without a copy. Bytes are converted to `std::uint8_t` in one place, `byte_at()` in `wolaz.cpp`. |
| M5-0-15, pointer arithmetic other than indexing | `string_view::end()`, `span::end()` | `begin()` and `end()` are pointers, like `std::string_view`'s and `std::span`'s, so that a view works with range-for and the standard algorithms. The decoder and encoder themselves only index. |
| M5-2-8, conversion from `void*` to an object pointer | `function_ref` | Type erasure: the callable is stored as a `const void*` and cast back to its own type in the one function that calls it. |
| A12-1-4, single-argument constructors of fundamental type are explicit | `optional(const T&)` | Implicit for every `T`, like `std::optional`, so that `optional<int> x = 3` and passing `5` where an `optional<int>` is expected work. |
| A16-0-1, preprocessor only for includes | `#if __cplusplus` around the `err` definitions | C++14 needs out-of-class definitions of the `constexpr` static members, and C++17 deprecates them. |
| M11-0-1, A11-0-1, public data in a non-POD type | every generated `decode::M` | The public aggregate is the API. The structs meet A11-0-2 (public data only, no member functions), and are trivially copyable, but default member initializers make them non-POD, which keeps a default-constructed message valid. |
| A8-5-2, brace initialization | member initializers of generic `T` in `optional` and `expected` | `value_(value)` uses parentheses, because braces would pick an `std::initializer_list` constructor of `T` where one exists. |

Known gaps:

- Message and enum type names are not sanitized the way field names are, so
  a type whose name starts with an underscore, or a nested type whose parent
  ends in one, produces a reserved identifier (A17-0-1).
- A generated `parse()` names its parameters and locals `bytes`, `depth`,
  `msg`, `in` and `tag`. A message type with one of these names would be
  hidden by them (A2-10-1).
- The process rules (A0-4-3, A1-1-2, A1-2-1, A1-4-1, M0-3-1, A15-0-7, A15-0-8)
  call for a qualified toolchain, code metrics, static analysis and timing
  analysis, which this repository does not have.