# Wolaz protobuf runtime library

This is the runtime library which you include in your C++ projects, along with the generated code.

```c++
#include <wolaz.hpp>
```

The runtime library is the only dependency for generated code.
The runtime library has no dependencies except standard C++14.
The runtime library provides its own minimal
specialized implementations of some library types from later C++ standards.

`runtime/include/wolaz.hpp` carries the templates, and the wire-format readers and
writers which every decode and encode spends its time in (tags, varints,
fixed-width values, lengths and short LEN prefixes), so that they can be
inlined.

`runtime/src/wolaz.cpp` carries the other non-template wire-format functions.

## Types

| User API Types | |
|---|---|
| `encode<M>(buffer, fill) -> expected<size>` | The encoding entry point. Calls `fill` function with encoder `M` to serialize into the `span<char>` `buffer`, and returns the number of bytes written from start of the `buffer`. See [docs/ENCODE.md](../docs/ENCODE.md). |
| `decode<M>(buffer) -> expected <M>` | The decoding entry point. Deserializes one message `M` from a `span<const char>`. See [docs/DECODE.md](../docs/DECODE.md). |
| `expected<T, E>` | Minimal version of C++23 [`std::expected`](https://en.cppreference.com/cpp/utility/expected). `E` defaults to `string_view`. |
| `function_ref<R(Args...)>` | A non-owning, type-erased reference to a callable. Minimal version of C++26 [`std::function_ref`](https://en.cppreference.com/cpp/utility/functional/function_ref). |
| `filter_transform(range, fn)` | A C++20-ranges-style non-owning [range view](https://cppreference.com/cpp/ranges/view) of `range` viewed through `fn(A) -> optional<B>`. `nullopt` results are skipped. For building encoder input lazily. |
| `span<T>` | A minimal version of C++20 [`std::span`](https://en.cppreference.com/cpp/container/span). `span<char>` for `encode()`'s buffer, `span<const char>` for bytes to decode. Converts from arrays, from anything with `data()` and `size()`, and from `{pointer, size}`. Provides `begin()` and `end()`. |
| `optional<T>` | Minimal version of the C++17 [`std::optional`](https://en.cppreference.com/cpp/utility/optional). `T` must be default-constructible. |
| `string_view` | Minimal version of the C++17 [`std::string_view`](https://en.cppreference.com/cpp/string/basic_string_view). |
| `lazy<M>` | An undecoded submessage. Decode with `get()`. |
| `subrange<Codec>` | A lazy view of one decoding repeated field. Provides `begin()` and `end()` and *O(1)* `size()`. Use with range-for loops while decoding. |
| `err::*` | Errors as `string_view` constants. |


| Internal Types | |
|---|---|
| `internal_encode<M>(buffer, context, fill)` | Internal function called by `encode()`. Not a stable API. Provides extra arguments for tuning encode behavior. Takes a caller-owned `M::encoder_context`, so that LEN prefix guesses carry over from one message to the next. |
| `internal_decode<M>(bytes, depth)` | Internal function called by `decode()`. Not a stable API. Provides extra arguments for tuning decode behavior. For a message at nesting depth `depth`, which counts towards the recursion limit. For the bodies `lazy::for_each_occurrence()` hands out: decode each at the `lazy`'s `depth()`. |
| `cursor` | A non-owning read head over a byte range, with strict varint/tag/length decoding; each read returns an `optional`. |
| `codec::*` | One type per protobuf field type, mapping it to a C++ type and knowing how to read it. |
| `field_span` | Where a field's records lie in a message, as `parse()` finds them. |
| `writer` | A write head over the caller's buffer, used by generated encoders. |
| `len_width` | One LEN field's prefix-width guess. Each generated encoder class has an `encoder_context` struct holding one per LEN field, and its submessages' contexts. |

## Bazel

```
//runtime:wolaz
```

## Tests

`runtime/test/runtime_test.cpp` covers the wire-format layer directly: varint
boundaries and over-long rejection, zigzag, little-endian fixed widths, tag
validation, group skipping (including nesting and the depth limit), packed
and unpacked repeated fields and their
mixture, and UTF-8 validation. Its input is written out by hand or produced
with stock protobuf's encoder.

`test/example_test.cpp` covers the generated
API: each message is encoded by stock protobuf and decoded by wolaz.

`//runtime:wolaz` is built with `-std=c++14 -pedantic-errors`, and
`//test:cpp14_test` compiles the generated code the same way. The other test
builds are C++17, because stock protobuf and abseil require at least that, or
C++20 with `bazel test --config=cxx20`.

`//runtime:wolaz_std_test` also compiles `src/wolaz.cpp` as C++17 and as
C++20, with the same strict warnings, for projects that build the runtime
with a newer standard throughout instead of through Bazel. Bazel users always
get the C++14 build.

```sh
bazel test //runtime/test:all //test:all
```
