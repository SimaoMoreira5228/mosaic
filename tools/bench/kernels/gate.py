#!/usr/bin/env python3
"""Measure safe-container kernels against equivalent C and enforce reviewed budgets."""

from __future__ import annotations

import argparse
import json
import os
import re
import resource
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ALLOCATOR_COUNTER = r"""
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

static void* (*real_malloc)(size_t);
static void* (*real_calloc)(size_t, size_t);
static void* (*real_realloc)(void*, size_t);
static void (*real_free)(void*);
static unsigned long long allocations;
static unsigned long long releases;
static unsigned long long bytes;

static void resolve(void) {
    if (real_malloc != NULL) {
        return;
    }
    real_malloc = (void* (*)(size_t))dlsym(RTLD_NEXT, "malloc");
    real_calloc = (void* (*)(size_t, size_t))dlsym(RTLD_NEXT, "calloc");
    real_realloc = (void* (*)(void*, size_t))dlsym(RTLD_NEXT, "realloc");
    real_free = (void (*)(void*))dlsym(RTLD_NEXT, "free");
}

void* malloc(size_t size) {
    resolve();
    allocations += 1;
    bytes += (unsigned long long)size;
    return real_malloc(size);
}

void* calloc(size_t count, size_t size) {
    resolve();
    allocations += 1;
    bytes += (unsigned long long)(count * size);
    return real_calloc(count, size);
}

void* realloc(void* pointer, size_t size) {
    resolve();
    allocations += 1;
    bytes += (unsigned long long)size;
    return real_realloc(pointer, size);
}

void free(void* pointer) {
    resolve();
    releases += 1;
    real_free(pointer);
}

__attribute__((destructor)) static void report(void) {
    const char* path = getenv("MOSAIC_BENCH_ALLOC");
    if (path == NULL) {
        return;
    }
    int descriptor = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (descriptor < 0) {
        return;
    }
    char buffer[128];
    int length = snprintf(
        buffer,
        sizeof(buffer),
        "%llu %llu %llu\n",
        allocations,
        releases,
        bytes
    );
    if (length > 0) {
        ssize_t written = write(descriptor, buffer, (size_t)length);
        (void)written;
    }
    close(descriptor);
}
"""


def run_child(command: list[str], env: dict[str, str] | None = None):
    with tempfile.TemporaryFile() as out_file, tempfile.TemporaryFile() as err_file:
        started = time.perf_counter()
        pid = os.fork()
        if pid == 0:
            try:
                os.dup2(out_file.fileno(), 1)
                os.dup2(err_file.fileno(), 2)
                if env is None:
                    os.execvp(command[0], command)
                else:
                    os.execvpe(command[0], command, env)
            finally:
                os._exit(127)
        _, status, usage = os.wait4(pid, 0)
        elapsed = time.perf_counter() - started
        out_file.seek(0)
        err_file.seek(0)
        stdout = out_file.read().decode("utf-8", "replace")
        stderr = err_file.read().decode("utf-8", "replace")
        code = os.waitstatus_to_exitcode(status)
        return code, stdout, stderr, elapsed, usage.ru_maxrss * 1024


def measure_instructions(binary: str, repetitions: int):
    if shutil.which("perf") is None:
        return None
    command = [
        "perf",
        "stat",
        "-x,",
        "-r",
        str(repetitions),
        "-e",
        "instructions:u",
        "--",
        binary,
    ]
    completed = subprocess.run(
        command,
        text=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
        env={**os.environ, "LC_ALL": "C"},
        check=False,
    )
    if completed.returncode != 0:
        return None
    for line in completed.stderr.splitlines():
        fields = line.split(",")
        if len(fields) >= 3 and fields[2].startswith("instructions:u"):
            try:
                return int(fields[0])
            except ValueError:
                return None
    return None


def measure_binary(
    binary: str,
    repetitions: int,
    preload: str,
    work: Path,
    name: str,
):
    outputs = []
    times = []
    peak_rss = 0
    allocation_report = work / f"{name}.alloc"
    if allocation_report.exists():
        allocation_report.unlink()
    env = dict(os.environ)
    env["LD_PRELOAD"] = preload
    env["MOSAIC_BENCH_ALLOC"] = str(allocation_report)
    for _ in range(repetitions):
        code, stdout, stderr, elapsed, rss = run_child([binary], env)
        if code != 0:
            raise RuntimeError(f"{binary} exited {code}: {stderr}")
        outputs.append(stdout)
        times.append(elapsed)
        peak_rss = max(peak_rss, rss)
    if len(set(outputs)) != 1:
        raise RuntimeError(f"{binary} produced inconsistent output across runs")
    allocations = releases = allocated_bytes = 0
    if allocation_report.exists():
        fields = allocation_report.read_text().strip().split()
        if len(fields) == 3:
            allocations, releases, allocated_bytes = (int(field) for field in fields)
    instructions = measure_instructions(binary, repetitions)
    elapsed_seconds = statistics.median(times)
    return {
        "output": outputs[0],
        "instructions": instructions,
        "elapsed_seconds": elapsed_seconds,
        "allocations": allocations,
        "releases": releases,
        "allocated_bytes": allocated_bytes,
        "peak_rss_bytes": peak_rss,
        "binary_bytes": os.path.getsize(binary),
        "effective_bandwidth_bytes_per_second": (
            peak_rss / elapsed_seconds if elapsed_seconds > 0 else 0.0
        ),
    }


def ratio(left, right):
    if left is None or right is None:
        return None
    if right == 0:
        return 1.0 if left == 0 else float("inf")
    return float(left) / float(right)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mosaic", default=os.environ.get("MOSAIC", "mosaic"))
    parser.add_argument("--cc", default=os.environ.get("CC", "gcc"))
    parser.add_argument(
        "--budgets",
        default=str(Path(__file__).with_name("budgets.json")),
    )
    parser.add_argument("--kernels", nargs="*", default=None)
    parser.add_argument("--repetitions", type=int, default=3)
    parser.add_argument("--json", dest="json_path", default=None)
    parser.add_argument("--skip-instructions", action="store_true")
    arguments = parser.parse_args()

    root = Path(__file__).resolve().parent
    budgets = json.loads(Path(arguments.budgets).read_text())
    kernel_names = arguments.kernels or budgets.get("kernels", {}).keys()
    if not kernel_names:
        print("error: no kernels selected", file=sys.stderr)
        return 2

    mosaic = shutil.which(arguments.mosaic) or arguments.mosaic
    compiler = shutil.which(arguments.cc) or arguments.cc
    compiler_label = re.sub(r"[^A-Za-z0-9_.-]+", "_", arguments.cc)
    failed = False

    with tempfile.TemporaryDirectory(prefix="mosaic-kernels-") as temp_text:
        work = Path(temp_text)
        if arguments.skip_instructions:
            environment = dict(os.environ)
            environment["PATH"] = work.as_posix() + ":" + environment.get("PATH", "")
        else:
            environment = None

        counter_source = work / "alloc_counter.c"
        counter_library = work / "liballoc_counter.so"
        counter_source.write_text(ALLOCATOR_COUNTER)
        subprocess.run(
            [
                compiler,
                "-shared",
                "-fPIC",
                "-O2",
                str(counter_source),
                "-o",
                str(counter_library),
                "-ldl",
            ],
            check=True,
        )

        if arguments.skip_instructions:
            wrapper = work / "perf"
            wrapper.write_text("#!/bin/sh\nexit 1\n")
            wrapper.chmod(0o755)
            os.environ["PATH"] = work.as_posix() + ":" + os.environ.get("PATH", "")

        rows = []
        for kernel in kernel_names:
            mos_path = root / f"{kernel}.mos"
            c_path = root / f"{kernel}.c"
            generated = work / f"{kernel}.gen.c"
            environment = dict(os.environ)
            environment["MOSAIC_CACHE"] = "off"
            subprocess.run(
                [mosaic, "emit-c", str(mos_path), "-o", str(generated)],
                check=True,
                env=environment,
            )
            c_binary = work / f"{kernel}.c.{compiler_label}"
            mosaic_binary = work / f"{kernel}.mos.{compiler_label}"
            for source, target in ((c_path, c_binary), (generated, mosaic_binary)):
                subprocess.run(
                    [compiler, "-O2", str(source), "-o", str(target), "-lm"],
                    check=True,
                )

            c_metrics = measure_binary(
                str(c_binary),
                arguments.repetitions,
                str(counter_library),
                work,
                f"{kernel}.c",
            )
            mosaic_metrics = measure_binary(
                str(mosaic_binary),
                arguments.repetitions,
                str(counter_library),
                work,
                f"{kernel}.mos",
            )
            if c_metrics["output"] != mosaic_metrics["output"]:
                print(
                    f"error: {kernel} output mismatch: c={c_metrics['output']!r} "
                    f"mosaic={mosaic_metrics['output']!r}",
                    file=sys.stderr,
                )
                failed = True

            budgets_for_kernel = budgets["kernels"][kernel]
            metrics = {
                "instructions": ratio(
                    mosaic_metrics["instructions"],
                    c_metrics["instructions"],
                ),
                "elapsed": ratio(
                    mosaic_metrics["elapsed_seconds"],
                    c_metrics["elapsed_seconds"],
                ),
                "allocations": ratio(
                    mosaic_metrics["allocations"],
                    c_metrics["allocations"],
                ),
                "allocated_bytes": ratio(
                    mosaic_metrics["allocated_bytes"],
                    c_metrics["allocated_bytes"],
                ),
                "peak_rss": ratio(
                    mosaic_metrics["peak_rss_bytes"],
                    c_metrics["peak_rss_bytes"],
                ),
                "binary_size": ratio(
                    mosaic_metrics["binary_bytes"],
                    c_metrics["binary_bytes"],
                ),
                "effective_bandwidth": ratio(
                    mosaic_metrics["effective_bandwidth_bytes_per_second"],
                    c_metrics["effective_bandwidth_bytes_per_second"],
                ),
            }
            checks = {
                "instructions": ("max_instruction_ratio", "max"),
                "elapsed": ("max_time_ratio", "max"),
                "allocations": ("max_allocation_ratio", "max"),
                "allocated_bytes": ("max_allocation_bytes_ratio", "max"),
                "peak_rss": ("max_rss_ratio", "max"),
                "binary_size": ("max_binary_size_ratio", "max"),
                "effective_bandwidth": ("min_effective_bandwidth_ratio", "min"),
            }
            kernel_failures = []
            for metric, (budget_key, mode) in checks.items():
                budget = budgets_for_kernel.get(budget_key)
                value = metrics[metric]
                if budget is None or value is None:
                    continue
                if (mode == "max" and value > budget) or (mode == "min" and value < budget):
                    kernel_failures.append(
                        f"{metric}={value:.3f} violates {budget_key}={budget}"
                    )
            rows.append(
                {
                    "kernel": kernel,
                    "budgets": budgets_for_kernel,
                    "c": c_metrics,
                    "mosaic": mosaic_metrics,
                    "ratios": metrics,
                    "failures": kernel_failures,
                }
            )
            if kernel_failures:
                failed = True
            print(
                f"{kernel:<14} instr={metrics['instructions'] or 0:.2f}x "
                f"time={metrics['elapsed'] or 0:.2f}x "
                f"allocs={metrics['allocations'] or 0:.2f}x "
                f"bytes={metrics['allocated_bytes'] or 0:.2f}x "
                f"rss={metrics['peak_rss'] or 0:.2f}x "
                f"size={metrics['binary_size'] or 0:.2f}x "
                f"bw={metrics['effective_bandwidth'] or 0:.2f}x "
                f"{'PASS' if not kernel_failures else 'FAIL: ' + '; '.join(kernel_failures)}"
            )

        if arguments.json_path:
            Path(arguments.json_path).write_text(json.dumps(rows, indent=2) + "\n")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
