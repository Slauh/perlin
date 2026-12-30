#!/usr/bin/env bash
# Pass the original and previous Perlin checkout roots, followed by logical CPU IDs.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
header=src/client/systems/renderer/gpu/terrain/TranslucentSort.hpp
original="$(cd "$1" && pwd)/$header"
previous="$(cd "$2" && pwd)/$header"
shift 2
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
"${CXX:-g++}" -std=c++23 -O3 -I"$root/src" "-DPERLIN_ORIGINAL_SORT=\"$original\"" \
    "-DPERLIN_PREVIOUS_SORT=\"$previous\"" "$root/tools/TranslucentComparison.cpp" -o "$out/compare"
echo "cpu,fixture,round,version,median_ns,p99_ns,thread_median_ns,thread_p99_ns"
for core in "$@"; do
    taskset -c "$core" "$out/compare" | sed "s/^/$core,/"
done
