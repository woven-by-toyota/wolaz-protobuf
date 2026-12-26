# Development

Wolaz builds with [Bazel](https://bazel.build/), using the same layout and
conventions as Google's protobuf repository.

For each message, Wolaz generates a decoding C++ struct type and an encoding C++ class type.
In stock Protobuf, only one class type is generated and it can be used for both decoding and encoding.

## Project Goals

Wolaz can encode and decode Protobuf with zero dynamic allocation, and
constant-size stack allocation.

“Zero dynamic allocation” means that Wolaz never allocates dynamic memory,
and the Wolaz API never requires the user to allocate dynamic memory.

“Constant-size stack allocation” means that when Wolaz decodes a message
type `M`, it will always use the same amount of stack memory, independent
of the wire-encoded byte-length of `M`. And same for encoding.

Wolaz user-facing API is strongly type-safe. User mistakes tend to cause
compile-time type errors instead of encoding and decoding errors.

Wolaz user-facing API is wieldy. It is as easy to use the Wolaz lazy views of
message data as it is to use the dynamically-allocated message objects of stock
Protobuf.

## Requirements

- **Bazel**, via the host's `bazel` (bazelisk). Bazelisk reads `.bazelversion`
  and fetches that exact release, currently **8.8.1**. Bazel 9 does not work:
  the `compile_commands.json` extractor still calls `native.py_binary`, which
  Bazel 9 removed.
- **Clang and GCC.** Clang is the main compiler, as in protobuf's own Linux
  CI, and GCC is tested too; see [Compilers](#compilers). On Ubuntu,
  `sudo apt install clang` (GCC is usually already installed). Tested with
  Clang 18.1 and GCC 13.3. Clang 20, for `--config=clang20`, is optional:
  `sudo apt install clang-20`.

Everything else — protobuf 36.2, `protoc`, abseil, the conformance test
runner — comes from the Bazel Central Registry and is built from source by
Bazel. Nothing needs to be installed system-wide.

The first build compiles protobuf and abseil and takes a few minutes. Later
builds are incremental.

## Layout

| Path | Contents |
|---|---|
| `MODULE.bazel` | module dependencies (protobuf, abseil, rules_cc, …) |
| `.bazelrc` | C++17 default, compiler, C++20, sanitizer and `noconformance` configs |
| `.bazelversion` | the Bazel release bazelisk uses |
| `BUILD.bazel` | `refresh_compile_commands` |
| `bazel/` | `wolaz_proto_library`, the aspect behind it, shared copts, a platform per compiler |
| `runtime/` | the library users include; see `runtime/README.md` |
| `runtime/test/` | `runtime_test` |
| `test/` | `example_test`, `road_testwork_decode`, `road_testwork_encode`, `cpp14_test` and `allocation_test`, with the `.proto` files they use; see `test/README.md` |
| `docs/` | user documentation: `ENCODE.md` |
| `plugin/` | `protoc-gen-wolaz` and its `proto_lang_toolchain`; see `plugin/README.md` |
| `conformance/` | the two conformance testees and their failure lists; see `conformance/README.md` |
| `benchmark/` | encode and decode benchmarks against stock protobuf; see `benchmark/README.md` |
| `cmake/`, `CMakeLists.txt` | the CMake build, for CMake users; see `cmake/README.md` |
| `nix/`, `flake.nix`, `flake.lock` | the Nix flake, built with the CMake build; see `nix/README.md` |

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

## Warnings

Wolaz's own code is built with `-Wall -Wextra -Werror` (see
`bazel/copts.bzl`), so any warning fails the build. The flags are applied per
target, so they cover wolaz's code but not protobuf's or abseil's sources.

## Compilers

Clang is the default compiler, as in protobuf's own Linux CI. GCC is tested
too:

```sh
bazel test //...               # Clang
bazel test --config=gcc //...  # GCC
```

Wolaz code builds with `-Werror` under both, so a warning from either
compiler fails the build.

Bazel's auto-configured C++ toolchain uses whichever compiler `CC` names,
for every compile and link, and the `clang` and `gcc` configs in `.bazelrc`
set it; Bazel does not read `CXX`. `CC` names the C driver, `clang` or `gcc`,
rather than `clang++` or `g++`, because the same compiler also builds
protobuf's C sources (upb and utf8_range), which the C++ drivers would compile
as C++, and they are not valid C++. C++ sources are still compiled as C++, by
their file extension, and Bazel adds the C++ standard library to every link
itself.

Each compiler also builds into its own output directories:
`bazel-out/clang-fastbuild` and `bazel-out/gcc-fastbuild`, and
`bazel-out/clang-opt-exec` and `bazel-out/gcc-opt-exec` for the tools the
build runs, such as `protoc`. The
directories are named after a platform per compiler, `//bazel:clang` and
`//bazel:gcc`, which are both just the host platform. So switching compilers
reuses each one's earlier build rather than recompiling everything, protobuf
included. Switching still re-runs Bazel's toolchain detection and discards its
analysis cache, which takes a few seconds.

`bazel-bin` and `bazel-testlogs` point at the directories of the most recent
build, so they switch with the compiler too.

### C++20

Everything except the runtime library is C++17 by default, because protobuf
and abseil require at least that. `--config=cxx20` builds it as C++20
instead, with any compiler:

```sh
bazel test --config=cxx20 //...
bazel test --config=gcc --config=cxx20 //...
bazel test --config=clang20 --config=cxx20 //...
```

That covers the tests, the conformance testees, the benchmarks, protobuf and
abseil, and so every generated `.wolaz.hpp` and `wolaz.hpp` itself, which they
all include. `runtime/src/wolaz.cpp` and `//test:cpp14_test` stay C++14,
because they are what keeps Wolaz within C++14. (`//runtime:wolaz_std_test`
separately checks that `wolaz.cpp` also compiles warning-free as C++17 and
C++20, in every configuration.) Mixing standards in one
program is safe here: Wolaz uses its own types, such as `wolaz::string_view`
and `wolaz::optional`, not standard library types whose layout could differ
between standards.

The C++20 build has its own output directories, such as
`bazel-out/clang-fastbuild-cxx20`, so switching between C++17 and C++20 reuses
each one's earlier build. The tools the build runs, such as `protoc`, stay
C++17, so switching does not rebuild them.

`--config=cxx20` sets `--platform_suffix`, as the sanitizer configs do, and
only the last one given takes effect, so it is not for use together with
them.

### Clang 20 and the function effect analysis

`--config=clang20` builds with Clang 20, which has Clang's
[function effect analysis](https://clang.llvm.org/docs/FunctionEffectAnalysis.html);
Clang 18 does not. On Ubuntu, `sudo apt install clang-20`, beside the default
`clang`.

```sh
bazel test --config=clang20 //...
```

Clang 20 builds into its own directories, `bazel-out/clang20-fastbuild` and
so on, like the other compilers.

## Checking that Wolaz does not allocate

Two checks back the claim that Wolaz decodes and encodes without heap
allocation.

### At compile time, with Clang 20.

Functions in the runtime and the generated
code are marked `WOLAZ_NONALLOCATING`, which is `[[clang::nonallocating]]` on
compilers that have it and nothing on the others. With `--config=clang20`,
which adds `-Wfunction-effects`, Clang checks that each marked function, and
everything it calls, to any depth, does not allocate or free heap memory,
throw, use `thread_local` variables, or call through a function pointer to
unmarked code. `-Werror` makes any violation a build error, with notes
showing where the allocation is. Templates are checked where they are used,
so every generated message type in the build, including the conformance
suite's, is checked.

What is marked: decoding (`decode()`, `internal_decode()`, every generated
`parse()`, `lazy::get()`, `subrange` and its iterator, `cursor`), and the
encoder's own work (`writer`, and the generated encoder methods that take a
value). What is not: functions that call the caller's code, which is the
caller's business. These are `encode()` and `internal_encode()`, which call
the fill callback; the generated encoder methods that take a fill callback or
a range; `lazy::for_each_occurrence()`; `function_ref`; `filter_transform`;
and `optional` and `expected`, whose `T` may be any type.

### At run time, with any compiler

`//test:allocation_test` replaces the
global `operator new` and, on glibc without a sanitizer, `malloc`, `calloc`,
`realloc` and `aligned_alloc`, with versions that count their calls. It
decodes test messages, reading every field to every depth, including
recursive, repeated, map and oneof fields, and encodes them again, callbacks
included, into fixed buffers, and checks that the count did not change. It
also checks malformed input, a buffer too small, and that the counter counts.
`//test:allocation_test_opt` is the same test compiled with `-O2` in every
compilation mode, since an optimizing compiler may remove allocations whose
results are unused, which the counter's own checks must survive.

Neither is a formal proof. The function effect analysis has known gaps, and
the run-time test covers only the inputs it runs.

## Sanitizers

Same configuration names as protobuf's `.bazelrc`, with Clang. Each also has
a GCC form, prefixed `gcc-`:

AddressSanitizer:

```sh
bazel test --config=asan //...
bazel test --config=gcc-asan //...
```

UndefinedBehaviorSanitizer:

```sh
bazel test --config=ubsan //...
bazel test --config=gcc-ubsan //...
```

ThreadSanitizer:

```sh
bazel test --config=tsan //...
bazel test --config=gcc-tsan //...
```

All of them run the full conformance suite with the testee instrumented.

Each sanitizer and compiler builds into its own output directory, such as
`bazel-out/clang-dbg-asan` and `bazel-out/gcc-dbg-asan`, so switching between
configs reuses earlier builds rather than recompiling. Bazel still prints
`Build options ... have changed, discarding analysis cache` when you switch,
because the options differ by design; re-analysis takes a few seconds.

Limitations:

- **ubsan instruments wolaz's own sources only** (`runtime/`,
  `conformance/` and `test/`). Under GCC, `-fsanitize=undefined` breaks the
  compile of abseil's hash containers, so protobuf and abseil are built
  without it, and the Clang form does the same so that both check the same
  code. The runtime library is linked into every binary, so it is still
  checked.
- **tsan runs tests with ASLR disabled** (`setarch -R`). On recent kernels,
  TSan otherwise aborts at startup with `unexpected memory mapping`.
- **There is no msan config.** MemorySanitizer needs every library in the
  program, the C++ standard library included, to be built with it. protobuf
  runs its MSan build in a dedicated Docker image for that reason.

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


## Decoder Design

One struct per message, `decode::M`, in a namespace `decode` nested inside the
namespace named by the proto package.
See [docs/DECODE.md](../docs/DECODE.md).
It is a constant-size aggregate of
lazily-borrowed field views, with only public data members. A free function
`parse(wolaz::type_tag<M>, bytes, depth)` in the same namespace fills it from
a buffer; call it through `wolaz::decode<M>()` or `wolaz::lazy<M>::get()`,
which find it by argument-dependent lookup.

Enums are generated into the same `decode` namespace. Stock protobuf generates
into the package namespace itself, so a wolaz header and a stock protobuf
header for the same `.proto` can be included in one translation unit.

| proto | `decode::M` member |
|---|---|
| singular scalar | `wolaz::optional<T>` |
| `string` / `bytes` | `wolaz::optional<wolaz::string_view>` |
| singular message | `wolaz::lazy<decode::Sub>` |
| repeated scalar | `wolaz::subrange<codec>` |
| repeated message | `wolaz::subrange<codec::message_<...>>` |
| `map<K, V>` | `subrange` of the entry type |
| enum | `decode::E`, an `enum class : std::int32_t` |
| oneof | one member per alternative, plus `<oneof> <oneof>_case`, where `<oneof>` is a nested `enum class` |

Nested types are flattened with `_` (`Outer.Inner` becomes `Outer_Inner`) so
that every generated struct is forward-declarable, which recursive definitions
require. A singular message field is a `wolaz::lazy<M>`, which is the same size
whatever `M` is — that is what lets `TestAllTypesProto3.NestedMessage` hold a
`TestAllTypesProto3` without anything being allocated.

### Limitations

- No extensions. Extension fields are skipped like any other unknown field.

### Decisions worth knowing about

**Presence.** Every singular field is a `wolaz::optional` (or a `lazy`, which
also knows whether it is set), so you can tell "absent" from "present with the
default value" for fields with explicit presence. For an implicit-presence
field (proto3 singular), the encoder omits the default value, so it decodes as
absent.

**Oneofs.** Protobuf resolves a oneof by *wire* order: the last member on the
wire wins, which is not necessarily the one with the highest field number. So
`parse()` records the winner in `<oneof>_case`. Use that, not which members
happen to be set, to tell which one applies.

The type of `<oneof>_case` is an `enum class` nested in the message struct and
named after the oneof. It has one enumerator per member, named like the member
field and valued by its field number, plus `NOT_SET = 0`:

```c++
struct RoadPart {
  // uint64 id = 1;
  ::wolaz::optional<std::uint64_t> id{};

  // RoadLane lane = 2;
  ::wolaz::lazy<::decode::RoadLane> lane{};

  // RoadStop stop = 3;
  ::wolaz::lazy<::decode::RoadStop> stop{};

  // Which member of oneof `part` was set: the last one on the wire.
  enum class part : std::uint32_t {
    NOT_SET = 0U,
    lane = 2U,
    stop = 3U,
  };
  part part_case{part::NOT_SET};
};
```

protoc rejects a oneof that shares a name with a field, so the enum's name
never collides with a member. If a oneof member is itself called `NOT_SET`, the
"none" enumerator becomes `NOT_SET1`.

**Names.** Field, oneof and enum value names are kept as written, except
where C++ would not allow them. C++ reserves identifiers that begin with an
underscore or contain two in a row, so leading underscores are dropped and
runs of underscores collapsed: `_field_name3` becomes `field_name3` and
`field__name4_` becomes `field_name4_`. A C++ keyword gets a trailing
underscore. If a changed name collides with another name in the same scope,
it gets a numeric suffix; names that needed no change never do.

**UTF-8 in `string` fields** is checked only where Protobuf requires it:
always in proto3, never in proto2, and in editions unless the field or file
sets `features.utf8_validation = NONE` (the edition 2023 default is `VERIFY`).
`FieldDescriptor::requires_utf8_validation()` decides. A field that is
checked fails to decode with `wolaz::err::invalid_utf8`; one that is not
decodes like `bytes`, and its C++ type is the same either way,
`wolaz::optional<wolaz::string_view>`.

**Enums are treated as open**, including proto2 closed enums: any value on the
wire is returned as is. Stock protobuf diverts an unrecognised value of a
closed enum into its unknown-field set instead. Use the generated
`<Enum>_IsValid()` to tell the cases apart.

**Unknown fields are skipped.** A field number the message does not declare is
stepped over during decoding and not stored, because keeping a variable number
of them would mean allocating. It cannot be inspected afterwards.

**Validation is per level, materialisation is lazy.** `parse()` makes a
single pass that fills the singular fields and validates everything else in
the message, including each element of every repeated field, so malformed
input at that level is reported by `parse()` rather than in the middle of an
iteration. A submessage is only checked for being a well-formed record: its
contents are validated when `lazy::get()` decodes it. So `parse()` never calls
another `parse()`, and decoding is free of recursion. Nothing is stored for
repeated or nested fields; the `subrange` and `lazy` handles re-read them on
demand. While walking, `parse()` notes where each such field's records are,
so a handle reads only that span of the message, and `subrange::size()` is
O(1).

### How fields are found

Wolaz doesn't copy repeated fields or submessages out of the input. A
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

## Encoder Design

One encoder class per message, `encode::M`, in a namespace `encode`
next to `decode`. It has one method per field, which writes that field into
the caller's buffer; nested messages are written through callbacks that take
the submessage's encoder. See [docs/ENCODE.md](../docs/ENCODE.md).

The encoder in the builder style below: generated
`encode::M` classes, `wolaz::encode()`, and the guess-and-`memmove`
LEN prefixes, with guesses kept in each encoder class's `encoder_context`:
on the stack for `wolaz::encode()`, or owned by the caller for
`wolaz::internal_encode()`. See
[docs/ENCODE.md](docs/ENCODE.md) for how to use it. The notes below are the
design discussion that led to it.

### Limitations

- Encoders do not check that `required` fields are set, or that `string`
  fields are valid UTF-8, as stock protobuf's encoder does not.

### Repeated Fields Design Discussion

From the example `road_testwork.proto`, 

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
hints to the public user API, or to `internal_encode()`.

## gRPC

The [**gRPC**](https://protobuf.dev/programming-guides/proto3/#services)
system allocates dynamic memory for the HTTP/2 sessions and everything,
so maybe there is no point in making Wolaz generate C++ for gRPC?
Anyone who is using gRPC can just use stock Protobuf.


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
| A16-0-1, preprocessor only for includes | `WOLAZ_NONALLOCATING` | `[[clang::nonallocating]]` exists only in Clang 19 and later, and other compilers warn about an attribute they do not know, so it is defined only where `__has_cpp_attribute` says the compiler has it. |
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
