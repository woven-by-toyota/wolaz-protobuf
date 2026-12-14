#!/usr/bin/env python3
"""Generates SVG bar charts and RESULT.md from proto_benchmark's JSON output.

Usage:
    generate.py RESULTS_JSON OUTPUT_DIR

RESULTS_JSON is Google Benchmark output, written with
--benchmark_out_format=json. With --benchmark_repetitions, the median of the
repetitions is used. OUTPUT_DIR is the benchmark directory: the charts go in
OUTPUT_DIR/charts, one per operation and message, and the tables in
OUTPUT_DIR/RESULT.md.

Usually run by `bazel run -c opt //benchmark:charts`, which runs the
benchmarks first.
"""

from __future__ import annotations

import json
import math
import sys
from dataclasses import dataclass
from pathlib import Path

# The operations, their variants in chart order, and the variant the others
# are compared with.
OPERATIONS = {
    "BM_Encode": {
        "title": "Encode",
        "slug": "encode",
        "baseline": "Stock",
        "variants": ["Stock", "Wolaz", "WolazContext"],
    },
    "BM_Decode": {
        "title": "Decode",
        "slug": "decode",
        "baseline": "StockHeap",
        "variants": ["StockHeap", "StockArena", "StockReused", "Wolaz"],
    },
}

# Variants that are benchmarked but left out of RESULT.md and its charts.
NOT_SHOWN = {"WolazContext"}

# Woven by Toyota palette: grays for stock protobuf, reds for wolaz.
COLORS = {
    "Stock": "#6F7278",
    "StockArena": "#6F7278",
    "StockHeap": "#AAAAAA",
    "StockReused": "#414449",
    "Wolaz": "#EB0A1E",
    "WolazContext": "#A6192E",
}

MIB = 1024 * 1024


class Error(Exception):
    pass


# ── Parsing ─────────────────────────────────────────────────────────────


@dataclass(frozen=True)
class Results:
    # {operation: {message: {variant: MiB/s}}}
    throughput: dict[str, dict[str, dict[str, float]]]
    context: dict
    repetitions: int


def parse(data: dict) -> Results:
    """Extracts each benchmark's bytes_per_second from Google Benchmark JSON.

    Uses the median aggregate where there is one, and otherwise the mean of
    the benchmark's iteration runs.
    """
    medians: dict[str, float] = {}
    runs: dict[str, list[float]] = {}
    repetitions = 1
    for b in data.get("benchmarks", []):
        if "bytes_per_second" not in b:
            continue
        name = b.get("run_name", b["name"])
        if b.get("run_type") == "aggregate":
            if b.get("aggregate_name") == "median":
                medians[name] = b["bytes_per_second"]
        else:
            runs.setdefault(name, []).append(b["bytes_per_second"])
        repetitions = max(repetitions, int(b.get("repetitions", 1)))

    throughput: dict[str, dict[str, dict[str, float]]] = {}
    for name in sorted(set(medians) | set(runs)):
        parts = name.split("/")
        if len(parts) != 3 or parts[0] not in OPERATIONS:
            continue
        operation, message, variant = parts
        value = medians.get(name)
        if value is None:
            value = sum(runs[name]) / len(runs[name])
        throughput.setdefault(operation, {}).setdefault(message, {})[variant] = (
            value / MIB
        )
    return Results(throughput, data.get("context", {}), repetitions)


def message_key(message: str) -> tuple[str, int]:
    """Sorts Message2 before Message10."""
    digits = message.rstrip("0123456789")
    number = message[len(digits):]
    return (digits, int(number) if number else -1)


# ── Charts ──────────────────────────────────────────────────────────────


def nice_max(value: float) -> float:
    magnitude = 10 ** math.floor(math.log10(value))
    for step in (1, 1.2, 1.5, 2, 2.5, 3, 4, 5, 6, 8, 10):
        if value <= step * magnitude:
            return step * magnitude
    return 10 * magnitude


def format_number(value: float, unit: str) -> str:
    if unit == "GiB/s":
        return f"{value:.2f}"
    return f"{value:,.0f}"


def chart(title: str, bars: list[tuple[str, float]]) -> str:
    """A horizontal bar chart of (label, MiB/s), as SVG. `bars` must not be
    empty: the axis is scaled to the largest bar."""
    bar_h = 24
    bar_gap = 6
    label_w = 120
    chart_left = label_w + 12
    chart_w = 480
    top = 58
    bottom = 40
    svg_w = chart_left + chart_w + 90
    plot_h = len(bars) * (bar_h + bar_gap) - bar_gap
    svg_h = top + plot_h + bottom

    unit = "MiB/s"
    scale_factor = 1.0
    if max(v for _, v in bars) >= 10 * 1024:
        unit = "GiB/s"
        scale_factor = 1 / 1024
    values = [v * scale_factor for _, v in bars]
    axis_max = nice_max(max(values))
    scale = chart_w / axis_max
    n_grid = 5

    out: list[str] = []
    a = out.append
    a(f'<svg xmlns="http://www.w3.org/2000/svg" width="{svg_w}" '
      f'height="{svg_h}" viewBox="0 0 {svg_w} {svg_h}" role="img">')
    a(f"  <title>{title}</title>")
    a("  <style>")
    a("    text { font-family: -apple-system, BlinkMacSystemFont, "
      '"Segoe UI", Helvetica, Arial, sans-serif; }')
    a("    .title { font-size: 16px; font-weight: 600; fill: #24292f; }")
    a("    .subtitle { font-size: 12px; fill: #57606a; }")
    a("    .label { font-size: 12px; fill: #24292f; }")
    a("    .value { font-size: 11px; fill: #57606a; }")
    a("    .axis { font-size: 11px; fill: #57606a; }")
    a("    .grid { stroke: #d0d7de; stroke-width: 0.5; }")
    a("  </style>")
    a('  <rect width="100%" height="100%" fill="white"/>')
    a(f'  <text x="{svg_w / 2:g}" y="24" text-anchor="middle" '
      f'class="title">{title}</text>')
    a(f'  <text x="{svg_w / 2:g}" y="42" text-anchor="middle" '
      f'class="subtitle">Throughput, {unit}: higher is better</text>')

    for i in range(n_grid + 1):
        tick = axis_max * i / n_grid
        x = chart_left + tick * scale
        a(f'  <line x1="{x:.1f}" y1="{top - 4}" x2="{x:.1f}" '
          f'y2="{top + plot_h + 4}" class="grid"/>')
        a(f'  <text x="{x:.1f}" y="{top + plot_h + 18}" text-anchor="middle" '
          f'class="axis">{format_number(tick, unit)}</text>')
    a(f'  <text x="{chart_left + chart_w / 2:g}" y="{svg_h - 6}" '
      f'text-anchor="middle" class="axis">{unit}</text>')

    for i, ((label, _), value) in enumerate(zip(bars, values)):
        y = top + i * (bar_h + bar_gap)
        w = max(value * scale, 1.0)
        color = COLORS.get(label, "#888B8D")
        a(f'  <text x="{label_w}" y="{y + bar_h / 2 + 4:.1f}" '
          f'text-anchor="end" class="label">{label}</text>')
        a(f'  <rect x="{chart_left}" y="{y}" width="{w:.1f}" height="{bar_h}" '
          f'rx="2" fill="{color}"/>')
        a(f'  <text x="{chart_left + w + 5:.1f}" y="{y + bar_h / 2 + 4:.1f}" '
          f'class="value">{format_number(value, unit)}</text>')
    a("</svg>")
    return "\n".join(out) + "\n"


def shown(spec: dict) -> list[str]:
    """The operation's variants that RESULT.md and its charts show."""
    return [v for v in spec["variants"] if v not in NOT_SHOWN]


def shown_bars(spec: dict, row: dict[str, float]) -> list[tuple[str, float]]:
    """The (variant, MiB/s) bars of one message's chart: its results for the
    variants that are shown. Empty if it has none, for example a message
    with results only for variants in NOT_SHOWN, which gets no chart."""
    return [(v, row[v]) for v in shown(spec) if v in row]


def chart_name(operation: str, message: str) -> str:
    return f"{OPERATIONS[operation]['slug']}-{message.lower()}.svg"


# ── RESULT.md ───────────────────────────────────────────────────────────


def cell(value: float | None, baseline: float | None) -> str:
    if value is None:
        return "—"
    text = f"{value:,.0f}"
    if baseline is None or value == baseline:
        return text
    diff = (value - baseline) / baseline * 100
    sign = "+" if diff > 0 else "−"
    return f"{text} ({sign}{abs(diff):.0f}%)"


def describe_machine(context: dict, cpu_model: str | None) -> list[str]:
    lines = []
    if cpu_model:
        lines.append(f"- CPU: {cpu_model}")
    if "num_cpus" in context:
        mhz = context.get("mhz_per_cpu")
        lines.append(f"- {context['num_cpus']} CPUs"
                     + (f" at {mhz:,.0f} MHz" if mhz else ""))
    caches = context.get("caches", [])
    if caches:
        parts = []
        for c in caches:
            size = c["size"]
            size_text = (f"{size // MIB} MiB" if size >= MIB
                         else f"{size // 1024} KiB")
            # num_sharing is how many CPUs share each cache.
            count = (context.get("num_cpus", 0) // c["num_sharing"]
                     if c.get("num_sharing") else 0)
            parts.append(f"L{c['level']} {c['type'].lower()} {size_text}"
                         + (f" (×{count})" if count else ""))
        lines.append("- Caches: " + ", ".join(parts))
    if "date" in context:
        lines.append(f"- Date: {context['date']}")
    return lines


def result_md(results: Results, cpu_model: str | None) -> str:
    baselines = " and ".join(
        f"from `{spec['baseline']}` for {spec['title'].lower()}"
        for spec in OPERATIONS.values())
    out: list[str] = [
        "# Benchmark results",
        "",
        "Generated by `bazel run -c opt //benchmark:charts`; do not edit.",
        "See [README.md](README.md) for what each benchmark measures.",
        "",
        "Throughput in MiB/s of encoded protobuf, higher is better, with the",
        f"difference {baselines}. Messages and data are from",
        "fleetbench v2.1's protobuf workload. "
        + (f"Each value is the median of {results.repetitions} repetitions."
           if results.repetitions > 1 else "Each value is from one run."),
        "",
    ]
    machine = describe_machine(results.context, cpu_model)
    if machine:
        out += machine + [""]

    for operation, spec in OPERATIONS.items():
        by_message = results.throughput.get(operation, {})
        # Only the messages that have a chart, so that every chart linked
        # below exists.
        messages = sorted((m for m in by_message
                           if shown_bars(spec, by_message[m])),
                          key=message_key)
        if not messages:
            continue
        variants = shown(spec)
        out += [f"## {spec['title']}", ""]
        out.append("| Message | " + " | ".join(f"`{v}`" for v in variants) + " |")
        out.append("|---|" + "|".join("---:" for _ in variants) + "|")
        for message in messages:
            row = by_message[message]
            baseline = row.get(spec["baseline"])
            out.append(f"| {message} | "
                       + " | ".join(cell(row.get(v), baseline) for v in variants)
                       + " |")
        out.append("")
        for message in messages:
            out.append(f"![{spec['title']} {message}]"
                       f"(charts/{chart_name(operation, message)})")
        out.append("")
    return "\n".join(out)


# ── Main ────────────────────────────────────────────────────────────────


def cpu_model_name() -> str | None:
    try:
        for line in Path("/proc/cpuinfo").read_text().splitlines():
            if line.startswith("model name"):
                return line.split(":", 1)[1].strip()
    except OSError:
        pass
    return None


def write_outputs(results: Results, out_dir: Path,
                  cpu_model: str | None) -> list[Path]:
    """Writes the charts and RESULT.md under `out_dir`; returns their paths."""
    if not results.throughput:
        raise Error("no BM_Encode or BM_Decode results with bytes_per_second")
    charts_dir = out_dir / "charts"
    charts_dir.mkdir(parents=True, exist_ok=True)
    written = []
    for operation, spec in OPERATIONS.items():
        for message, row in results.throughput.get(operation, {}).items():
            bars = shown_bars(spec, row)
            if not bars:
                continue  # nothing to draw: chart() needs at least one bar
            path = charts_dir / chart_name(operation, message)
            path.write_text(chart(f"{spec['title']}: {message}", bars))
            written.append(path)
    path = out_dir / "RESULT.md"
    path.write_text(result_md(results, cpu_model))
    written.append(path)
    return written


def generate(results_json: Path, out_dir: Path) -> list[Path]:
    data = json.loads(results_json.read_text())
    build_type = data.get("context", {}).get("library_build_type")
    if build_type == "debug":
        raise Error("the benchmark was not built optimized: run with -c opt")
    return write_outputs(parse(data), out_dir, cpu_model_name())


def main(argv: list[str]) -> int:
    if len(argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    try:
        for path in generate(Path(argv[1]), Path(argv[2])):
            print(f"wrote {path}")
    except Error as e:
        print(f"error: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
