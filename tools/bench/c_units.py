#!/usr/bin/env python3
"""Benchmark C translation-unit granularity modes on a synthetic multi-module package."""

from __future__ import annotations

import argparse
import json
import os
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def parse_timings(text: str) -> dict[str, float]:
    values = {}
    for line in text.splitlines():
        stripped = line.strip()
        if not stripped or stripped == "timings:":
            continue
        if ":" in stripped:
            key, _, value = stripped.partition(":")
            number = value.strip().split()[0]
            try:
                values[key.strip()] = float(number)
            except ValueError:
                continue
    return values


def build_project(project: Path, modules: int, functions: int) -> None:
    source = project / "src"
    source.mkdir(parents=True, exist_ok=True)
    (project / "mosaic.toml").write_text('[package]\nname = "c_unit_probe"\n')
    for module in range(modules):
        lines = [f"module m{module};", ""]
        for function in range(functions):
            lines.append(
                f"pub fn step{function}(value: i64) -> i64 {{\n"
                f"    return value + ({module * 31 + function + 1});\n"
                f"}}\n"
            )
        (source / f"m{module}.mos").write_text("\n".join(lines))
    main = ["module main;", ""]
    for module in range(modules):
        main.append(f"import m{module};")
    main.append("")
    main.append("fn work(limit: i64) -> i64 {")
    main.append("    var total: i64 = 0;")
    main.append("    var index: i64 = 0;")
    main.append("    while index < limit {")
    for module in range(modules):
        for function in range(functions):
            main.append(
                f"        total += m{module}.step{function}(index);"
            )
    main.append("        index += 1;")
    main.append("    }")
    main.append("    return total;")
    main.append("}")
    main.append("")
    main.append("fn main() {")
    main.append("    print(work(20000));")
    main.append("}")
    (source / "main.mos").write_text("\n".join(main) + "\n")


def run_build(
    mosaic: str,
    project: Path,
    cache: Path,
    output: Path,
    mode: str,
    batch_size: int,
) -> tuple[float, dict[str, float]]:
    command = [
        mosaic,
        "build",
        "-o",
        str(output),
        "--timings",
        "--c-units",
        mode,
    ]
    if mode == "batch":
        command += ["--c-batch-size", str(batch_size)]
    environment = {**os.environ, "MOSAIC_CACHE": str(cache)}
    started = time.perf_counter()
    completed = subprocess.run(
        command,
        cwd=project,
        env=environment,
        text=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=False,
    )
    elapsed = time.perf_counter() - started
    if completed.returncode != 0:
        raise RuntimeError(
            f"build failed for {mode}: {completed.stderr}{completed.stdout}"
        )
    return elapsed, parse_timings(completed.stderr)


def measure_binary(binary: Path, repetitions: int) -> float:
    times = []
    for _ in range(repetitions):
        started = time.perf_counter()
        completed = subprocess.run(
            [str(binary)],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            check=False,
        )
        times.append(time.perf_counter() - started)
        if completed.returncode != 0:
            raise RuntimeError(f"benchmark program exited {completed.returncode}")
    return statistics.median(times)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mosaic", default=os.environ.get("MOSAIC", "mosaic"))
    parser.add_argument("--modules", type=int, default=24)
    parser.add_argument("--functions", type=int, default=8)
    parser.add_argument("--limit", type=int, default=20000)
    parser.add_argument("--repetitions", type=int, default=3)
    parser.add_argument(
        "--modes",
        nargs="+",
        default=["function", "batch:16", "batch:64", "whole"],
    )
    parser.add_argument("--json", dest="json_path", default=None)
    arguments = parser.parse_args()

    mosaic = shutil.which(arguments.mosaic) or arguments.mosaic
    if Path(mosaic).exists():
        mosaic = str(Path(mosaic).resolve())
    results = []
    with tempfile.TemporaryDirectory(prefix="mosaic-c-units-") as temp_text:
        root = Path(temp_text)
        for mode_spec in arguments.modes:
            parts = mode_spec.split(":")
            mode = parts[0]
            batch_size = int(parts[1]) if len(parts) > 1 else 16
            project = root / f"project_{mode_spec.replace(':', '_')}"
            build_project(project, arguments.modules, arguments.functions)
            cache = root / f"cache_{mode_spec.replace(':', '_')}"
            output = project / "program"
            cold, cold_timings = run_build(
                mosaic,
                project,
                cache,
                output,
                mode,
                batch_size,
            )
            checksum = subprocess.run(
                [str(output)],
                text=True,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                check=False,
            )
            if checksum.returncode != 0:
                raise RuntimeError(checksum.stderr)
            runtime = measure_binary(output, arguments.repetitions)
            binary_size = output.stat().st_size

            leaf = project / "src" / "m0.mos"
            text = leaf.read_text()
            edited = text.replace("return value + (1);", "return value + (2);", 1)
            if edited == text:
                raise RuntimeError("benchmark source edit did not match")
            leaf.write_text(edited)
            rebuild, rebuild_timings = run_build(
                mosaic,
                project,
                cache,
                output,
                mode,
                batch_size,
            )
            no_change, no_change_timings = run_build(
                mosaic,
                project,
                cache,
                output,
                mode,
                batch_size,
            )
            result = {
                "mode": mode_spec,
                "cold_seconds": cold,
                "rebuild_seconds": rebuild,
                "no_change_seconds": no_change,
                "runtime_seconds": runtime,
                "binary_bytes": binary_size,
                "output": checksum.stdout.strip(),
                "cold_timings": cold_timings,
                "rebuild_timings": rebuild_timings,
                "no_change_timings": no_change_timings,
            }
            results.append(result)
            print(
                f"{mode_spec:<10} cold={cold * 1000:7.1f}ms "
                f"rebuild={rebuild * 1000:7.1f}ms "
                f"nochange={no_change * 1000:6.1f}ms "
                f"run={runtime * 1000:6.2f}ms "
                f"size={binary_size:6d} "
                f"c-units={int(cold_timings.get('c-units', 0))}"
            )
        if arguments.json_path:
            Path(arguments.json_path).write_text(json.dumps(results, indent=2) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
