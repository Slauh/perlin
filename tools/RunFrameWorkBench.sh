#!/usr/bin/env bash
# Run from either checkout. Pass the original source directory to compare.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
compiler="${CXX:-g++}"
flags=(-std=c++23 -O3 -ffunction-sections -fdata-sections -Wl,--gc-sections -pthread)
build_frame_bench() {
    local source="$1" target="$2"
    shift 2
    "$compiler" "${flags[@]}" "$@" -I"$source/src" "$root/tools/FrameWorkBench.cpp" \
        "$source/src/world/level/"{Level,Chunk,chunk/ChunkSection,chunk/ChunkCodec}.cpp -o "$out/$target"
}
build_frame_bench "$root" candidate
if [[ $# -gt 0 ]]; then
    build_frame_bench "$1" baseline -DPERLIN_BENCH_BASELINE
fi
for bench in GenerationQueueBench SectionSelectionBench; do
    "$compiler" "${flags[@]}" -I"$root/src" -I"$root/perlite/src" "$root/tools/$bench.cpp" -o "$out/$bench"
done
for ((round=1; round<=${ROUNDS:-1}; round++)); do
    echo "Round $round"
    order=(baseline candidate)
    if ((round % 2 == 0)); then
        order=(candidate baseline)
    fi
    for target in "${order[@]}"; do
        if [[ -x "$out/$target" ]]; then
            echo "$target"
            "$out/$target"
        fi
    done
    "$out/GenerationQueueBench"
    "$out/SectionSelectionBench"
done
