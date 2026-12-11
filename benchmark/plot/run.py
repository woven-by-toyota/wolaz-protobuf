#!/usr/bin/env python3
"""Runs the protobuf benchmarks and writes benchmark/RESULT.md and its charts.

    bazel run -c opt //benchmark:charts [-- BENCHMARK_FLAGS...]

Runs proto_benchmark's BM_Encode and BM_Decode benchmarks with 5
repetitions, then generate.py over the results, writing into the source
tree. Flags after `--` are passed to the benchmark after the defaults, so
they can override them, for example --benchmark_repetitions=10.
"""

from __future__ import annotations

import os
import subprocess
import sys
import tempfile
from pathlib import Path

from benchmark.plot import generate

DEFAULT_FLAGS = [
    "--benchmark_filter=^BM_(Encode|Decode)/",
    "--benchmark_repetitions=5",
    "--benchmark_report_aggregates_only=true",
]


def main(argv: list[str]) -> int:
    if len(argv) < 2:
        print("usage: run.py PROTO_BENCHMARK [BENCHMARK_FLAGS...]", file=sys.stderr)
        return 2
    benchmark = Path(argv[1]).resolve()
    workspace = os.environ.get("BUILD_WORKSPACE_DIRECTORY")
    if not workspace:
        print("error: run this with `bazel run -c opt //benchmark:charts`",
              file=sys.stderr)
        return 2

    with tempfile.TemporaryDirectory() as tmp:
        results = Path(tmp) / "results.json"
        command = [str(benchmark), *DEFAULT_FLAGS, *argv[2:],
                   f"--benchmark_out={results}",
                   "--benchmark_out_format=json"]
        if subprocess.run(command).returncode != 0:
            print("error: the benchmark failed", file=sys.stderr)
            return 1
        try:
            for path in generate.generate(results, Path(workspace) / "benchmark"):
                print(f"wrote {path.relative_to(workspace)}")
        except generate.Error as e:
            print(f"error: {e}", file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
