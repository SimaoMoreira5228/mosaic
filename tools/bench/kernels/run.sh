#!/usr/bin/env bash
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
mosaic="${MOSAIC:-mosaic}"
work="${WORK_DIR:-$(mktemp -d)}"
repetitions="${REPETITIONS:-5}"
kernels=(vec_push_pop vec_string hash_map json_scan slot_pool tree_walk)

mkdir -p "$work"

measure() {
    local binary="$1"
    LC_ALL=C perf stat -x, -r "$repetitions" -e instructions:u,task-clock "$binary" 2>&1 >/dev/null |
        awk -F, '$3 == "instructions:u" { instructions = $1 } $3 ~ /^task-clock/ { milliseconds = $1 } END { printf "%d %.1f", instructions, milliseconds }'
}

printf "%-14s %-6s %-8s %14s %10s %10s\n" kernel cc version instructions ms bytes

for kernel in "${kernels[@]}"; do
    "$mosaic" emit-c "$here/$kernel.mos" -o "$work/$kernel.gen.c"

    for compiler in gcc clang; do
        "$compiler" -O2 "$here/$kernel.c" -o "$work/$kernel.c.$compiler"
        "$compiler" -O2 "$work/$kernel.gen.c" -o "$work/$kernel.mos.$compiler" -lm

        for version in c mos; do
            binary="$work/$kernel.$version.$compiler"
            read -r instructions milliseconds <<<"$(measure "$binary")"
            printf "%-14s %-6s %-8s %14s %10s %10s\n" \
                "$kernel" "$compiler" "$version" "$instructions" "$milliseconds" "$(stat -c %s "$binary")"
        done
    done
done
