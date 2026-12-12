# Wolaz Conformance

Wolaz testees for
[Google conformance runner](https://github.com/protocolbuffers/protobuf/tree/main/conformance).


## Current result

```
CONFORMANCE SUITE PASSED: 2816 successes, 2816 skipped, 17 expected failures, 0 unexpected failures.
CONFORMANCE SUITE PASSED: 0 successes, 909 skipped, 0 expected failures, 0 unexpected failures.
```

The runner runs two suites against the testee, one after the other, and
prints a summary for each:

1. **Binary and JSON suite** (5649 tests). Its binary tests run against five
   payload messages, all of which the testee decodes with wolaz:

   | Message | Syntax | Binary tests |
   |---|---|---|
   | `protobuf_test_messages.proto2.TestAllTypesProto2` (and `TestAllRequiredTypesProto2`) | proto2 | 707 |
   | `protobuf_test_messages.proto3.TestAllTypesProto3` | proto3 | 707 |
   | `protobuf_test_messages.editions.proto2.TestAllTypesProto2` (and `TestAllRequiredTypesProto2`) | edition 2023, written to behave like proto2 | 702 |
   | `protobuf_test_messages.editions.proto3.TestAllTypesProto3` | edition 2023, written to behave like proto3 | 707 |
   | `protobuf_test_messages.editions.TestAllTypesEdition2023` | edition 2023 features, such as `DELIMITED` encoding | 10 |

   That is 2833 binary tests: 2816 pass and 17 are expected failures.
2. **Text-format suite** (909 tests). Every test has text-format input or
   output, so the testee skips them all.

Verified with protobuf v36.2, and again with the testee built under
AddressSanitizer and UndefinedBehaviorSanitizer.

## Bazel

```sh
bazel test //conformance:conformance_test --test_output=all
```

```sh
bazel test //conformance:conformance_encode_test --test_output=all
```

The first runs the suite against `wolaz_conformer`, which encodes its
responses with stock protobuf; the second against `wolaz_encode_conformer`,
which encodes them with wolaz. See `conformance/README.md`.

These use protobuf's own `conformance_test` macro. Its runner script always
passes `--enforce_recommended`, and the target adds
`--maximum_edition 2023` and `--failure_list conformance/failure_list_wolaz.txt`.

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

## Two testees

There are two testees, each run through the whole suite:

| Target | Testee | Request decoded by | Response encoded by | Failure list |
|---|---|---|---|---|
| `//conformance:conformance_test` | `wolaz_conformer` | wolaz | stock protobuf | `failure_list_wolaz.txt` |
| `//conformance:conformance_encode_test` | `wolaz_encode_conformer` | wolaz | wolaz | `failure_list_wolaz_encode.txt` |

`wolaz_conformer` checks the decoder alone. `wolaz_encode_conformer` checks
the decoder and encoder together: it decodes with wolaz and writes every
decoded value straight back out with the wolaz-generated encoders, in
field-number order. Its result:

```
CONFORMANCE SUITE PASSED: 2808 successes, 2816 skipped, 25 expected failures, 0 unexpected failures.
CONFORMANCE SUITE PASSED: 0 successes, 909 skipped, 0 expected failures, 0 unexpected failures.
```

Its failures are the decoder's 17, plus 8 that compare the bytes of the
response with stock protobuf's. When a singular message field occurs more
than once, stock protobuf merges the occurrences and writes one record.
`wolaz_encode_conformer` never assembles the message, so it writes one record
per occurrence, in wire order. That is equivalent, since a parser merges them
back, and passes the tests that compare parsed messages, but not the two
(`ValidDataOneofBinary.MESSAGE.Merge` and `.MultipleValuesForSameField`, in
four syntaxes) that compare bytes.

## How a test is answered

`wolaz_conformer` produces the response in two steps:

1. **wolaz decodes** the payload with wolaz-generated code.
2. **Stock protobuf encodes.** `wolaz_conformer.cpp` copies every decoded
   value into the matching stock protobuf message: `wolaz::optional` fields when
   set, repeated fields with range-for loops over the wolaz `subrange`s, maps
   entry by entry, and submessages recursively. Stock protobuf then encodes
   that message for the response.

The harness compares the response with what the reference implementation
produces, so every value wolaz decodes is checked, not just whether it accepts
the payload.

The copy follows the wire format's merge rules: scalars last-wins, repeated
fields concatenate, and a singular message field that arrives more than once
is merged occurrence by occurrence using `wolaz::lazy::for_each_occurrence`.

Two stock-protobuf behaviours are reproduced by the copy, on the stock side,
because wolaz itself does not have them:

- **Closed enums.** wolaz returns any enum value it reads. For a proto2 enum
  value that is not a declared member, stock protobuf puts it in the message's
  unknown-field set instead of the field, and the copy does the same.
- **Required fields.** wolaz does not enforce `required`. Stock parsing
  rejects a `TestAllRequiredTypesProto2` payload that leaves one unset, so the
  testee reports a parse error when the copied message is not initialized.

A payload wolaz rejects is reported as `parse_error`, which is the expected
outcome for the suite's many malformed-input cases. wolaz validates a
submessage only when it is decoded, so a malformed submessage is found during
the copy, which decodes every submessage, and is also reported as
`parse_error`.

The request/response envelope is handled with stock protobuf.

## What is skipped, and why

wolaz is a binary wire-format decoder; it has no JSON or text-format parser or
printer. The harness counts `skipped` responses separately from failures.

| Suite | Skipped | Why |
|---|---|---|
| Binary and JSON | 2272 | binary input, JSON output: "wolaz has no JSON support" |
| Binary and JSON | 542 | JSON input: "wolaz has no JSON parser" |
| Binary and JSON | 2 | `protobuf_test_messages.edition_unstable.TestAllTypesEditionUnstable`, which is in edition `UNSTABLE`, beyond the plugin's maximum edition (2023) |
| Text format | 564 | text-format output: "wolaz has no text-format support" |
| Text format | 345 | text-format input: "wolaz has no text-format parser" |

## What fails, and why

Seventeen tests, listed with a full explanation in `failure_list_wolaz.txt`.
All seventeen fail for one reason: **wolaz does not preserve unknown fields**,
and it has no extensions, so it decodes an extension as an unknown field.

When wolaz decodes a field number that the message does not declare, it steps
over it. The field is not stored anywhere and cannot be inspected afterwards.
Keeping a variable number of unknown fields would mean allocating, and
zero-heap-allocation decoding is the point of the library. Stock protobuf
keeps them in an `UnknownFieldSet` and writes them back out, and these tests
check for that:

| Tests | What they send | Why wolaz's output differs |
|---|---|---|
| `UnknownVarint`, `UnknownOrdering` (proto2, proto3, and both again in editions syntax) | field numbers `TestAllTypesProto2/3` does not declare | wolaz skips them, so the response has no unknown fields |
| `ValidMessageSetEncoding` and its three variants | extensions inside `message_set_correct` | `MessageSetCorrect` declares no fields, only an extension range, and wolaz has no extensions, so its whole content is unknown and skipped |
| `MessageSetEncoding.UnknownExtension` | an undeclared extension inside `message_set_correct` | stock protobuf keeps it as an unknown field; wolaz skips it |
| `ValidDelimitedExtension.GroupLike`, `.NotGroupLike` (edition 2023) | a `DELIMITED` message extension of `TestAllTypesEdition2023` | wolaz skips it, so the response has no extension |
| `AcceptInvalidUtf8.Bytes.Extension` (edition 2023) | a `bytes` extension holding invalid UTF-8 | wolaz accepts the payload, as required, but drops the extension |
| `RejectInvalidUtf8.String.Extension` (edition 2023, recommended) | a `string` extension holding invalid UTF-8 | wolaz does not know the field is a `string`, so it skips it and accepts the payload, which should be rejected |

Extensions declared on `TestAllTypesProto2` itself (field numbers 120–200) are
skipped the same way, but no conformance test sends one.

### Decoder non-conforming: Unknown fields

Fields that the message does not declare are skipped. They are not stored and
cannot be inspected after decoding. Extensions are skipped the same way.

### Decoder conforming, with caller help: concatenated messages

Protobuf requires that two encoded messages concatenated together
[parse as their merge](https://protobuf.dev/programming-guides/encoding/#last-one-wins):

1. Singular scalar, string and bytes fields: the last value wins.
2. Singular message fields: the occurrences merge recursively.
3. Repeated fields: the elements of every occurrence concatenate.

How Wolaz handles each:

1. Singular scalar, string and bytes fields: the last value wins, as
   required, at no extra cost.
2. Singular message fields: Wolaz does not merge them. `lazy::get()` decodes
   only the last occurrence. To get the merged result, visit every occurrence
   with `lazy::for_each_occurrence`, decode each one with
   `wolaz::internal_decode<M>(body, lazy.depth())`, and apply them in wire
   order yourself, at every level that may be merged. (Stock protobuf also
   discards a oneof member's earlier occurrences when a different member of
   the oneof comes between them; `for_each_occurrence` does not.)
3. Repeated fields: the elements of every occurrence concatenate, as
   required. Wolaz records the span from the field's first record to its
   last. If other fields are interleaved in that span, as they are in
   concatenated messages, every iteration skips over them again.

Stock encoders write each field's records together, so messages constructed 
directly never have merged messages and interleaved fields. If you expect
to decode messages which were constructed by concatenation, rather than
directly, then stock protobuf may be faster (this is unmeasured).

## Stock Protobuf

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