# Benchmarks

Encode and decode benchmarks of stock Google protobuf and wolaz, on the
messages and data of the protobuf workload in Google's
[fleetbench](https://github.com/google/fleetbench) benchmarking suite.

```sh
bazel run -c opt //benchmark:proto_benchmark
```

Always benchmark with `-c opt`. Arguments after `--` go to
[Google Benchmark](https://github.com/google/benchmark/blob/main/docs/user_guide.md),
for example:

```sh
bazel run -c opt //benchmark:proto_benchmark -- --benchmark_filter=Message0 --benchmark_repetitions=5
```

## What is measured

Fleetbench release v2.1 has ten message types, `fleetbench.proto.Message0` to
`Message9`, in `fleetbench/proto/MessageN.proto`, and four data shapes for
each, set by its `MessageN_Set_1()` to `MessageN_Set_4()`. For each message
type, the corpus is one stock message per data shape, and its stock encoding.
Each benchmark iteration encodes or decodes the whole corpus.

| Benchmark | What each iteration does, for each corpus message |
|---|---|
| `BM_Encode/MessageN/Stock` | `SerializeToArray()` into a buffer |
| `BM_Encode/MessageN/Wolaz` | `wolaz::encode()` into a buffer, reading the same stock message |
| `BM_Encode/MessageN/WolazContext` | the same, keeping each message's `encoder_context` between iterations |
| `BM_Decode/MessageN/StockArena` | `ParseFromArray()` into a new message on a new arena |
| `BM_Decode/MessageN/StockHeap` | `ParseFromArray()` into a new message |
| `BM_Decode/MessageN/StockReused` | `ParseFromArray()` into the same message every iteration |
| `BM_Decode/MessageN/Wolaz` | `wolaz::decode()`, then every submessage decoded and every field read |

wolaz decodes lazily: `wolaz::decode()` alone validates the top-level message
and leaves its submessages undecoded. Reading every field and decoding every
submessage makes wolaz do at least the work that stock protobuf's eager parser
does.

The wolaz encoder reads its input from the stock message, through the stock
accessors, so both encoders start from the same data.

`BM_PROTO_Arena` and `BM_PROTO_NoArena` are fleetbench's own protobuf
benchmarks: a sequence of stock message operations, such as creating,
copying, merging, reflection, encoding and decoding. wolaz has no equivalent
of most of those operations, so they run with stock protobuf only, for
reference.

## Results

[RESULT.md](RESULT.md) has the latest results: a table and a chart per
message for encoding and for decoding, in MiB/s. To run the benchmarks again
and regenerate it and the charts:

```sh
bazel run -c opt //benchmark:charts
```

This runs the `BM_Encode` and `BM_Decode` benchmarks 5 times each, which
takes a few minutes, and uses the median of each. Flags after `--` go to the
benchmark, for example `-- --benchmark_repetitions=10`. Without `-c opt` it
refuses to write anything.

Results depend on the machine, the compiler and its flags, so `RESULT.md`
records the machine it ran on. To make runs more repeatable, see the Google
Benchmark guide to
[reducing variance](https://github.com/google/benchmark/blob/main/docs/reducing_variance.md).

## Comparing two commits

To see whether a change makes the benchmarks faster or slower, run the benchmarks
on different commits and compare the results with Google Benchmark's
[compare.py](https://github.com/google/benchmark/blob/main/docs/tools.md),
which has bazel target `//benchmark:compare`.

```sh
bazel run -c opt //benchmark:proto_benchmark -- --benchmark_out=$PWD/bench1.json
```

Switch commit (`git checkout ...`)

```sh
bazel run -c opt //benchmark:proto_benchmark -- --benchmark_out=$PWD/bench2.json
```

Compare the 2 benchmark results.

```sh
bazel run //benchmark:compare -- bench1.json bench2.json
```

For each benchmark, compare.py prints the change in time and in CPU time as
a percentage, negative for faster, and with repetitions, a Mann-Whitney U test's p-value: below 0.05
means the change is unlikely to be noise. Options go before the files, for
example `--no-utest`, `-a` for the aggregates only, and `--no-color`.
Relative paths are relative to where you run `bazel run`.

To test the chart generator:

```sh
bazel test //benchmark:generate_test
```

## Checks

Before benchmarking, every corpus message is encoded by wolaz and compared
byte for byte with its stock encoding, and decoded by wolaz. If any check
fails, nothing is benchmarked. To run only the checks:

```sh
bazel test //benchmark:proto_benchmark_test
```

## How it works

Fleetbench, Google Benchmark, rules_python, numpy and scipy are development
dependencies in `MODULE.bazel`. Every target here is tagged `manual`, so `bazel test //...`
neither downloads nor builds them.

| File | What it is |
|---|---|
| `fleetbench.BUILD.bazel` | the BUILD file for the fleetbench source archive, which builds only its protobuf messages and data with this repository's protobuf |
| `protoc-gen-wolaz-bench.cpp` | a protoc plugin that writes `MessageN.bench.hpp`: a `Fill()` for each message, which encodes a stock message with the wolaz encoder, and a `Walk()`, which reads every field of a wolaz-decoded message |
| `bench_glue_library.bzl` | runs `protoc-gen-wolaz-bench` over the fleetbench protos |
| `bench_support.hpp` | helpers for the generated code |
| `proto_benchmark.cpp` | the benchmarks and the checks |
| `plot/generate.py` | writes `RESULT.md` and the charts in `charts/` from the benchmarks' JSON output |
| `plot/run.py` | `//benchmark:charts`: runs the benchmarks, then `generate.py` |
| `plot/compare_runs.py` | `//benchmark:compare`: runs Google Benchmark's `tools/compare.py` |
| `plot/requirements_lock.txt` | the numpy and scipy that `tools/compare.py` needs |
| `google_benchmark_tools.BUILD.bazel` | the BUILD file for the Google Benchmark source archive, which provides only `tools/compare.py` |
| `compare_percent.patch` | makes `tools/compare.py` print its Time and CPU changes as percentages |

`protoc-gen-wolaz-bench` handles only what the fleetbench messages use, and
reports anything else, such as oneofs, maps and groups, as an error.

## Encoding Benchmark Notes

The encoding benchmark runner populates a Stock Google message datastructure, and then starts the clock for encoding
that datastructure to the buffer. Stock and Wolaz both walk this datastructure and write it to the buffer.

This is not really a good measurement to compare Stock against Wolaz, because in a real application Wolaz
skips the step of populating a Stock Google message datastructure. A Wolaz app would walk the app's native datastructure
and write directly to the buffer, with no intermediate message datastructure.

```mermaid
block-beta
  %% A grid of six columns: each `space` is an empty cell, so the boxes of each
  %% kind line up in a column whichever renderer draws it.
  columns 6
  t3["Stock<br/>Fleetbench<br/>workflow"] space:2 pb3["Google<br/>Protobuf<br/>datastructures"] space buf3["output buffer"]
  t4["Wolaz<br/>Fleetbench<br/>workflow"] space:2 pb4["Google<br/>Protobuf<br/>datastructures"] space buf4["output buffer"]
  t1["Stock<br/>production<br/>workflow"] app1["App<br/>native<br/>datastructures"] space pb1["Google<br/>Protobuf<br/>datastructures"] space buf1["output buffer"]
  t2["Wolaz<br/>production<br/>workflow"] app2["App<br/>native<br/>datastructures"] space:3 buf2["output buffer"]

  pb3 -- "encode to" --> buf3
  pb4 -- "encode to" --> buf4
  app1 -. "copy to<br>(not measured<br>by Fleetbench)" .-> pb1
  pb1 -- "encode to" --> buf1
  app2 -- "encode to" --> buf2

  classDef title fill:none,stroke:none,font-weight:bold
  class t1,t2,t3,t4 title
```

## Decoding Benchmark Notes

The Wolaz decoding benchmark testee `Walk()`s the entire message, instantiating every nested message `struct` and
dereferencing the iterator for every repeated field.
