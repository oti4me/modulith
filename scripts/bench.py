#!/usr/bin/env python3
# Copyright 2026 Modulith contributors. GPLv3 (see LICENSE).
"""Benchmark harness around `modulith-headless --bench` (S5, docs/06-performance-plan.md P0).

  scripts/bench.py run [--iterations N] [--save-baseline] [--filter REGEX] [--out FILE]
  scripts/bench.py micro [--save-baseline] [--out FILE]
  scripts/bench.py compare BASELINE.json CURRENT.json [--threshold 5] [--gate patches|golden|micro]

`run` times every spec in benchmarks/patches/ (48 kHz / 128 heavy patches) and
tests/golden/cases_v3/ (engine v2 golden cases), one process per spec, sequentially.
`--save-baseline` writes benchmarks/baseline/<machine>.json.

`compare` fails (exit 1) when a spec in a gated corpus (default: patches) regressed by more
than the threshold percent in best_mean_us. The golden cases are short single-voice renders
whose timings repeat only to about +/-6%, so they are reported but not gated. Numbers are
only comparable on the same machine and build fingerprint.

Per-module cost: each golden case enables one module on top of the init preset, so
`module_cost_pct` (CPU % of real time minus the init case's) approximates that module's
cost until in-engine per-module counters exist (P0 item 4).

`micro` runs the Google Benchmark DSP micro-benchmarks (benchmarks/micro, median of five
repetitions) into the same report format; `--save-baseline` writes
benchmarks/baseline/<machine>-micro.json.

Python standard library only.
"""

import argparse
import datetime
import json
import os
import platform
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CORPORA = {
    "patches": (os.path.join(ROOT, "benchmarks", "patches"), "init_1voice"),
    "golden": (os.path.join(ROOT, "tests", "golden", "cases_v3"), "v3_init_chord"),
}
METRIC = "best_mean_us"


def find_micro():
    for preset in ("release", "ci", "relwithdebinfo"):
        for name in ("modulith_dsp_benchmarks", "modulith_dsp_benchmarks.exe"):
            path = os.path.join(ROOT, "build", preset, "benchmarks", "micro", name)
            if os.path.isfile(path):
                return path
    return None


def micro(args):
    binary = args.binary or find_micro()
    if not binary:
        sys.exit("modulith_dsp_benchmarks not found; build it (cmake --build --preset release) or pass --binary")
    completed = subprocess.run([binary, "--benchmark_repetitions=5", "--benchmark_report_aggregates_only=true",
                                "--benchmark_format=json"], capture_output=True, text=True)
    if completed.returncode != 0:
        sys.exit(completed.stderr)
    data = json.loads(completed.stdout)
    group = {}
    for entry in data["benchmarks"]:
        if entry.get("aggregate_name") != "median":
            continue
        name = entry["run_name"]
        scale = {"ns": 1e-3, "us": 1.0, "ms": 1e3}[entry["time_unit"]]
        group[name] = {METRIC: entry["cpu_time"] * scale, "items_per_second": entry.get("items_per_second")}
        print(f"  micro/{name:<34} {group[name][METRIC]:10.3f} us")
    report = {
        "machine": {"id": machine_id(), "cpu": cpu_name(), "os": platform.system(), "arch": platform.machine(),
                    "logical_cpus": os.cpu_count()},
        "date": datetime.date.today().isoformat(),
        "metric": METRIC + " (median CPU time per call)",
        "results": {"micro": group},
    }
    out = args.out
    if args.save_baseline:
        out = os.path.join(ROOT, "benchmarks", "baseline", machine_id() + "-micro.json")
    if not out:
        out = os.path.join(ROOT, "build", "bench", "micro.json")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "w") as f:
        json.dump(report, f, indent=2, sort_keys=True)
        f.write("\n")
    print(f"Wrote {out}")


def find_headless():
    names = ["modulith-headless.exe", "modulith-headless"]
    for preset in ("release", "ci", "relwithdebinfo", "package"):
        base = os.path.join(ROOT, "build", preset, "src", "modulith_headless_artefacts")
        for sub in ("Release", "RelWithDebInfo", ""):
            for name in names:
                path = os.path.join(base, sub, name)
                if os.path.isfile(path):
                    return path
    return None


def cpu_name():
    system = platform.system()
    try:
        if system == "Darwin":
            return subprocess.check_output(["sysctl", "-n", "machdep.cpu.brand_string"], text=True).strip()
        if system == "Linux":
            with open("/proc/cpuinfo") as f:
                for line in f:
                    if line.startswith("model name"):
                        return line.split(":", 1)[1].strip()
    except (OSError, subprocess.CalledProcessError):
        pass
    return platform.processor() or "unknown-cpu"


def machine_id():
    # Derived from OS, architecture and CPU model only (never the host name).
    arch = platform.machine().lower().replace("amd64", "x86_64").replace("aarch64", "arm64")
    slug = re.sub(r"[^a-z0-9]+", "-", cpu_name().lower()).strip("-")
    return f"{platform.system().lower()}-{arch}-{slug}"


def block_cpu_pct(result):
    block_seconds = result["block_size"] / result["sample_rate"]
    return 100.0 * result[METRIC] * 1e-6 / block_seconds


def run(args):
    headless = args.headless or find_headless()
    if not headless:
        sys.exit("modulith-headless not found; build it (cmake --build --preset release) or pass --headless")

    pattern = re.compile(args.filter) if args.filter else None
    results = {}
    for corpus, (directory, reference) in CORPORA.items():
        if args.corpus and corpus not in args.corpus:
            continue
        specs = sorted(f for f in os.listdir(directory) if f.endswith(".json"))
        group = {}
        for spec_file in specs:
            name = spec_file[:-5]
            if pattern and not pattern.search(name) and name != reference:
                continue
            command = [headless, "--spec", os.path.join(directory, spec_file), "--bench", str(args.iterations)]
            completed = subprocess.run(command, capture_output=True, text=True)
            if completed.returncode != 0:
                sys.exit(f"{name}: {completed.stderr or completed.stdout}")
            result = json.loads(completed.stdout)
            result["block_cpu_pct"] = block_cpu_pct(result)
            group[name] = result
            print(f"  {corpus}/{name:<38} best {result[METRIC]:9.2f} us/block  p99 {result['p99_us']:9.2f}"
                  f"  max {result['max_us']:9.2f}  {result['block_cpu_pct']:7.3f}% of real time", flush=True)
        if reference in group:
            base = group[reference]["block_cpu_pct"]
            for result in group.values():
                result["module_cost_pct"] = result["block_cpu_pct"] - base
        results[corpus] = group

    builds = {r["build"] for group in results.values() for r in group.values()}
    report = {
        "machine": {"id": machine_id(), "cpu": cpu_name(), "os": platform.system(), "arch": platform.machine(),
                    "logical_cpus": os.cpu_count()},
        "build": builds.pop() if len(builds) == 1 else sorted(builds),
        "date": datetime.date.today().isoformat(),
        "iterations": args.iterations,
        "metric": METRIC,
        "results": results,
    }

    out = args.out
    if args.save_baseline:
        out = os.path.join(ROOT, "benchmarks", "baseline", machine_id() + ".json")
    if not out:
        out = os.path.join(ROOT, "build", "bench", "latest.json")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "w") as f:
        json.dump(report, f, indent=2, sort_keys=True)
        f.write("\n")
    print(f"Wrote {out}")


def compare(args):
    with open(args.baseline) as f:
        baseline = json.load(f)
    with open(args.current) as f:
        current = json.load(f)

    if baseline.get("machine", {}).get("id") != current.get("machine", {}).get("id"):
        print("warning: different machines; numbers are not comparable", file=sys.stderr)
    if baseline.get("build") != current.get("build"):
        print("note: different build fingerprints", file=sys.stderr)

    regressions = []
    print(f"{'spec':<48} {'baseline':>10} {'current':>10} {'change':>8}")
    for corpus, group in current["results"].items():
        for name, result in group.items():
            old = baseline["results"].get(corpus, {}).get(name)
            if not old:
                print(f"{corpus + '/' + name:<48} {'-':>10} {result[METRIC]:10.2f}      new")
                continue
            change = 100.0 * (result[METRIC] - old[METRIC]) / old[METRIC]
            flag = ""
            if change > args.threshold:
                if corpus in args.gate:
                    flag = "  REGRESSION"
                    regressions.append(name)
                else:
                    flag = "  (not gated)"
            print(f"{corpus + '/' + name:<48} {old[METRIC]:10.2f} {result[METRIC]:10.2f} {change:+7.1f}%{flag}")

    if regressions:
        print(f"{len(regressions)} regression(s) above {args.threshold}%: {', '.join(regressions)}")
        return 1
    print(f"No regressions above {args.threshold}%")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)

    run_parser = sub.add_parser("run", help="time the benchmark corpus")
    run_parser.add_argument("--headless", help="path to modulith-headless (default: build/release)")
    run_parser.add_argument("--iterations", type=int, default=5)
    run_parser.add_argument("--corpus", action="append", choices=sorted(CORPORA), help="limit to a corpus")
    run_parser.add_argument("--filter", help="regex on spec names (the init reference always runs)")
    run_parser.add_argument("--out", help="output JSON (default build/bench/latest.json)")
    run_parser.add_argument("--save-baseline", action="store_true", help="write benchmarks/baseline/<machine>.json")

    micro_parser = sub.add_parser("micro", help="run the DSP micro-benchmarks")
    micro_parser.add_argument("--binary", help="path to modulith_dsp_benchmarks (default: build/release)")
    micro_parser.add_argument("--out", help="output JSON (default build/bench/micro.json)")
    micro_parser.add_argument("--save-baseline", action="store_true",
                              help="write benchmarks/baseline/<machine>-micro.json")

    compare_parser = sub.add_parser("compare", help="compare two run outputs")
    compare_parser.add_argument("baseline")
    compare_parser.add_argument("current")
    compare_parser.add_argument("--threshold", type=float, default=5.0, help="max allowed slowdown in percent")
    compare_parser.add_argument("--gate", action="append", choices=sorted(CORPORA) + ["micro"],
                                help="corpus whose regressions fail the comparison (default: patches)")

    args = parser.parse_args()
    if args.command == "compare" and not args.gate:
        args.gate = ["patches"]
    if args.command == "run":
        run(args)
        return 0
    if args.command == "micro":
        micro(args)
        return 0
    return compare(args)


if __name__ == "__main__":
    sys.exit(main())
