#!/usr/bin/env python3
"""Phase 7 automated benchmark suite (doc_file/implementation.md Step 7.2).

Drives the real pregel_bsp_demo binary across worker counts {1, 2, 4, 8} and
graph sizes targeting {10k, 100k, 1M} edges, parses its own reported
wall-clock time (measured inside run_distributed_bsp -- see
src/bsp_demo_main.cpp -- so process-startup and graph-generation cost are
excluded from what's being compared), and writes a CSV plus speedup/runtime
charts.

Usage:
    python3 run_benchmark_suite.py [--binary PATH] [--workers 1,2,4,8]
                                    [--edge-targets 10000,100000,1000000]
                                    [--avg-degree 8] [--repeats 1]

Requires a Release, sanitizer-free build (sanitizer overhead would distort
the speedup curve):
    cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DPREGEL_SANITIZER=none
    cmake --build build-release --target pregel_bsp_demo -j$(nproc)
"""
import argparse
import csv
import re
import statistics
import subprocess
import sys
from pathlib import Path

RESULT_RE = {
    "converged": re.compile(r"converged:\s+(yes|no)"),
    "supersteps": re.compile(r"total supersteps:\s+(\d+)"),
    "wall_clock_ms": re.compile(r"wall-clock time:\s+([\d.]+) ms"),
    "mismatches": re.compile(r"distance mismatches:\s+(\d+) / (\d+)"),
    "edges": re.compile(r"graph:\s+(\d+) vertices,\s+(\d+) edges"),
}


def run_once(binary: Path, num_vertices: int, workers: int, timeout_s: int) -> dict:
    proc = subprocess.run(
        [str(binary), str(num_vertices), str(workers), "0"],
        capture_output=True,
        text=True,
        timeout=timeout_s,
    )
    out = proc.stdout
    result = {"vertices": num_vertices, "workers": workers, "exit_code": proc.returncode}
    for key, pattern in RESULT_RE.items():
        m = pattern.search(out)
        if not m:
            continue
        if key == "converged":
            result[key] = m.group(1) == "yes"
        elif key == "wall_clock_ms":
            result[key] = float(m.group(1))
        elif key == "mismatches":
            result["mismatches"] = int(m.group(1))
        elif key == "edges":
            result["edges"] = int(m.group(2))
        else:
            result[key] = int(m.group(1))
    if proc.returncode != 0:
        print(f"    [warn] exit code {proc.returncode}, stderr:\n{proc.stderr[:500]}", file=sys.stderr)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--binary", default="../build-release/pregel_bsp_demo")
    parser.add_argument("--workers", default="1,2,4,8")
    parser.add_argument("--edge-targets", default="10000,100000,1000000")
    parser.add_argument("--avg-degree", type=int, default=8)
    parser.add_argument("--repeats", type=int, default=1, help="repeats per (size, workers); median is kept")
    parser.add_argument("--timeout", type=int, default=300, help="per-run timeout in seconds")
    parser.add_argument("--out-dir", default="results")
    args = parser.parse_args()

    script_dir = Path(__file__).resolve().parent
    binary = (script_dir / args.binary).resolve()
    if not binary.exists():
        print(f"error: {binary} not found -- build it first (see this script's docstring)", file=sys.stderr)
        sys.exit(1)

    out_dir = script_dir / args.out_dir
    out_dir.mkdir(parents=True, exist_ok=True)

    worker_counts = [int(w) for w in args.workers.split(",")]
    edge_targets = [int(e) for e in args.edge_targets.split(",")]

    rows = []
    for edge_target in edge_targets:
        vertex_count = max(2, edge_target // args.avg_degree)
        print(f"=== graph tier: ~{edge_target:,} edges ({vertex_count:,} vertices) ===")
        for workers in worker_counts:
            samples = []
            for rep in range(args.repeats):
                print(f"  workers={workers} rep={rep + 1}/{args.repeats} ...", end=" ", flush=True)
                try:
                    res = run_once(binary, vertex_count, workers, args.timeout)
                except subprocess.TimeoutExpired:
                    print("TIMEOUT")
                    continue
                if not res.get("converged") or res.get("mismatches", 1) != 0:
                    print(f"FAILED (converged={res.get('converged')}, mismatches={res.get('mismatches')})")
                    continue
                print(f"{res.get('wall_clock_ms', float('nan')):.1f} ms")
                samples.append(res)

            if not samples:
                continue
            median = statistics.median(s["wall_clock_ms"] for s in samples)
            rows.append(
                {
                    "edge_target": edge_target,
                    "vertices": vertex_count,
                    "edges": samples[0].get("edges", edge_target),
                    "workers": workers,
                    "wall_clock_ms_median": median,
                    "supersteps": samples[0].get("supersteps"),
                    "samples": len(samples),
                }
            )

    if not rows:
        print("error: no successful runs -- nothing to report", file=sys.stderr)
        sys.exit(1)

    # Speedup relative to the same tier's 1-worker run (falls back to the
    # smallest worker count present if 1 wasn't in --workers).
    by_tier = {}
    for row in rows:
        by_tier.setdefault(row["edge_target"], []).append(row)
    for tier_rows in by_tier.values():
        tier_rows.sort(key=lambda r: r["workers"])
        baseline_ms = tier_rows[0]["wall_clock_ms_median"]
        baseline_workers = tier_rows[0]["workers"]
        for row in tier_rows:
            row["speedup_vs_baseline"] = baseline_ms / row["wall_clock_ms_median"]
            row["baseline_workers"] = baseline_workers
            row["efficiency"] = row["speedup_vs_baseline"] / row["workers"]

    csv_path = out_dir / "speedup_results.csv"
    fieldnames = [
        "edge_target",
        "vertices",
        "edges",
        "workers",
        "wall_clock_ms_median",
        "supersteps",
        "samples",
        "speedup_vs_baseline",
        "baseline_workers",
        "efficiency",
    ]
    with open(csv_path, "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=fieldnames)
        writer.writeheader()
        for row in rows:
            writer.writerow(row)
    print(f"\nWrote {len(rows)} rows to {csv_path}")

    try:
        make_charts(rows, out_dir)
    except ImportError:
        print("matplotlib not installed -- skipping charts (CSV is still written). `pip install matplotlib`.")


def make_charts(rows, out_dir: Path):
    import matplotlib

    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    by_tier = {}
    for row in rows:
        by_tier.setdefault(row["edge_target"], []).append(row)

    fig, (ax_speedup, ax_runtime) = plt.subplots(1, 2, figsize=(12, 5))

    for edge_target, tier_rows in sorted(by_tier.items()):
        tier_rows.sort(key=lambda r: r["workers"])
        workers = [r["workers"] for r in tier_rows]
        speedup = [r["speedup_vs_baseline"] for r in tier_rows]
        runtime = [r["wall_clock_ms_median"] for r in tier_rows]
        label = f"~{edge_target:,} edges"
        ax_speedup.plot(workers, speedup, marker="o", label=label)
        ax_runtime.plot(workers, runtime, marker="o", label=label)

    if by_tier:
        max_workers = max(r["workers"] for rows_ in by_tier.values() for r in rows_)
        ax_speedup.plot([1, max_workers], [1, max_workers], "k--", alpha=0.3, label="ideal linear speedup")

    ax_speedup.set_xlabel("worker processes")
    ax_speedup.set_ylabel("speedup vs. smallest worker count")
    ax_speedup.set_title("Speedup vs. worker count")
    ax_speedup.legend(fontsize=8)
    ax_speedup.grid(alpha=0.3)

    ax_runtime.set_xlabel("worker processes")
    ax_runtime.set_ylabel("wall-clock time (ms)")
    ax_runtime.set_yscale("log")
    ax_runtime.set_title("Runtime vs. worker count")
    ax_runtime.legend(fontsize=8)
    ax_runtime.grid(alpha=0.3)

    fig.suptitle("Pregel-CPP distributed BSP engine -- Phase 7 benchmark suite")
    fig.tight_layout()
    chart_path = out_dir / "speedup_chart.png"
    fig.savefig(chart_path, dpi=150)
    print(f"Wrote chart to {chart_path}")


if __name__ == "__main__":
    main()
