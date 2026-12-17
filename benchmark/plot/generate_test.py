"""Tests for generate.py, on a small hand-written benchmark result."""

import json
import re
import tempfile
import unittest
from pathlib import Path

from benchmark.plot import generate

MIB = 1024 * 1024


def run(name, value, aggregate=None):
    entry = {"name": name, "run_name": name, "bytes_per_second": value * MIB,
             "repetitions": 3}
    if aggregate:
        entry.update(name=f"{name}_{aggregate}", run_type="aggregate",
                     aggregate_name=aggregate)
    else:
        entry["run_type"] = "iteration"
    return entry


SAMPLE = {
    "context": {
        "date": "2026-12-11T12:00:00+00:00",
        "num_cpus": 4,
        "mhz_per_cpu": 3000,
        "library_build_type": "release",
        "caches": [{"type": "Data", "level": 1, "size": 32768, "num_sharing": 2}],
    },
    "benchmarks": [
        run("BM_Encode/Message10/Stock", 200),
        run("BM_Encode/Message10/Wolaz", 100),
        run("BM_Encode/Message2/Stock", 999, "mean"),
        run("BM_Encode/Message2/Stock", 400, "median"),
        run("BM_Encode/Message2/Wolaz", 500, "median"),
        run("BM_Encode/Message2/WolazContext", 600, "median"),
        run("BM_Decode/Message2/StockHeap", 200, "median"),
        run("BM_Decode/Message2/StockArena", 100, "median"),
        run("BM_Decode/Message2/Wolaz", 50, "median"),
        {"name": "BM_PROTO_Arena", "run_type": "iteration"},
    ],
}


class ParseTest(unittest.TestCase):
    def test_median_is_used(self):
        results = generate.parse(SAMPLE)
        self.assertEqual(results.throughput["BM_Encode"]["Message2"]["Stock"], 400)
        self.assertEqual(results.repetitions, 3)

    def test_other_benchmarks_are_ignored(self):
        results = generate.parse(SAMPLE)
        self.assertEqual(set(results.throughput), {"BM_Encode", "BM_Decode"})

    def test_message_order(self):
        self.assertEqual(sorted(["Message10", "Message2"], key=generate.message_key),
                         ["Message2", "Message10"])


class ChartTest(unittest.TestCase):
    def test_bars_scale_with_values(self):
        svg = generate.chart("Encode: Message2", [("Stock", 400), ("Wolaz", 200)])
        self.assertIn("<title>Encode: Message2</title>", svg)
        widths = [float(w) for w in re.findall(r'<rect x="[^"]*" y="[^"]*" '
                                                r'width="([^"]*)"', svg)]
        self.assertEqual(len(widths), 2)
        self.assertAlmostEqual(widths[0], 2 * widths[1], delta=0.2)

    def test_large_values_use_gib(self):
        svg = generate.chart("x", [("Stock", 20 * 1024)])
        self.assertIn("GiB/s", svg)


class OutputTest(unittest.TestCase):
    def test_writes_charts_and_result(self):
        with tempfile.TemporaryDirectory() as tmp:
            results_json = Path(tmp) / "results.json"
            results_json.write_text(json.dumps(SAMPLE))
            written = generate.generate(results_json, Path(tmp))
            names = sorted(p.name for p in written)
            self.assertEqual(names, ["RESULT.md", "decode-message2.svg",
                                     "encode-message10.svg", "encode-message2.svg"])
            md = (Path(tmp) / "RESULT.md").read_text()
            self.assertIn("## Encode", md)
            self.assertIn("## Decode", md)
            self.assertLess(md.index("| Message2 |"), md.index("| Message10 |"))
            self.assertIn("| Message2 | 400 | 500 (+25%) |\n", md)
            self.assertIn("| Message2 | 200 | 100 (−50%) | — | 50 (−75%) |", md)
            self.assertIn("from `Stock` for encode and from `StockHeap` for decode", md)
            self.assertNotIn("StockHeapWalk", md)
            self.assertIn("median of 3 repetitions", md)
            self.assertNotIn("WolazContext", md)
            svg = (Path(tmp) / "charts" / "encode-message2.svg").read_text()
            self.assertIn(">Wolaz<", svg)
            self.assertNotIn("WolazContext", svg)

    def test_message_with_only_hidden_variants_gets_no_chart(self):
        # Message3 has a result only for a variant that is not shown, so it
        # has nothing to chart: it gets no chart, and RESULT.md neither
        # lists it nor links to a chart for it.
        data = dict(SAMPLE, benchmarks=SAMPLE["benchmarks"] + [
            run("BM_Encode/Message3/WolazContext", 700, "median")])
        with tempfile.TemporaryDirectory() as tmp:
            results_json = Path(tmp) / "results.json"
            results_json.write_text(json.dumps(data))
            written = generate.generate(results_json, Path(tmp))
            self.assertNotIn("encode-message3.svg", [p.name for p in written])
            md = (Path(tmp) / "RESULT.md").read_text()
            self.assertNotIn("Message3", md)
            self.assertIn("encode-message2.svg", md)

    def test_operation_with_only_hidden_variants_gets_no_section(self):
        data = dict(SAMPLE, benchmarks=[
            run("BM_Encode/Message2/WolazContext", 600, "median"),
            run("BM_Decode/Message2/Wolaz", 50, "median")])
        with tempfile.TemporaryDirectory() as tmp:
            results_json = Path(tmp) / "results.json"
            results_json.write_text(json.dumps(data))
            written = generate.generate(results_json, Path(tmp))
            self.assertEqual(sorted(p.name for p in written),
                             ["RESULT.md", "decode-message2.svg"])
            md = (Path(tmp) / "RESULT.md").read_text()
            self.assertNotIn("## Encode", md)
            self.assertIn("## Decode", md)

    def test_refuses_debug_build(self):
        data = dict(SAMPLE, context=dict(SAMPLE["context"],
                                         library_build_type="debug"))
        with tempfile.TemporaryDirectory() as tmp:
            results_json = Path(tmp) / "results.json"
            results_json.write_text(json.dumps(data))
            with self.assertRaises(generate.Error):
                generate.generate(results_json, Path(tmp))
            self.assertFalse((Path(tmp) / "RESULT.md").exists())


if __name__ == "__main__":
    unittest.main()
