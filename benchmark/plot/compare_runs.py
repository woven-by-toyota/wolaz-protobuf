#!/usr/bin/env python3
"""Compares two benchmark runs with Google Benchmark's tools/compare.py.

    bazel run //benchmark:compare -- base.json new.json

Each argument is a JSON file written with --benchmark_out_format=json, or a
benchmark binary, which compare.py runs. Relative paths are relative to the
directory `bazel run` was started from. compare.py's options, which come
before the files, and its other modes work too, for example:

    bazel run //benchmark:compare -- --no-utest -a base.json new.json
"""

from __future__ import annotations

import os
import sys

import compare

MODES = {"benchmarks", "filters", "benchmarksfiltered"}
# compare.py's options that come before the mode and take a value.
OPTIONS_WITH_VALUE = {"-d", "--dump_to_json", "--alpha"}


def arguments(argv: list[str], cwd: str) -> list[str]:
    """compare.py's arguments: the `benchmarks` mode if none is given, and
    paths that exist in `cwd` made absolute."""
    args = list(argv)
    i = 0
    while i < len(args) and args[i].startswith("-"):
        i += 2 if args[i] in OPTIONS_WITH_VALUE else 1
    if i < len(args) and args[i] not in MODES:
        args.insert(i, "benchmarks")
    return [os.path.join(cwd, a)
            if not a.startswith("-") and os.path.exists(os.path.join(cwd, a))
            else a
            for a in args]


def main() -> None:
    cwd = os.environ.get("BUILD_WORKING_DIRECTORY", os.getcwd())
    sys.argv = [sys.argv[0], *arguments(sys.argv[1:], cwd)]
    compare.main()


if __name__ == "__main__":
    main()
