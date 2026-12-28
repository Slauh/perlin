# Performance regression checks

The renderer's CPU/GPU terrain-selection comparison uses delayed native GPU
queries and CPU recording time. A completed, concordant trial may be reused
for up to 900 selection calls in one of 16 workload profiles. The profiles
match section-count bands and relevant rendering configuration, not an exact
camera view; in-flight timing trials still require an unchanged view. World
unload clears all learned results. A profile is a bounded heuristic, not a
proof that all scenes in that band have equal rendering cost.

Material bucket metadata uploads only changed contiguous ranges. Replacing
its GPU buffer invalidates the upload mirror. Under memory pressure the
arena may retire even its last empty page; occupied pages and in-flight
allocations retain their normal protection. ParallelFor publishes helper jobs
in a single batch. RGSS collapses four taps only when they resolve to the same
texels at both mip levels. There is no intentional change to graphics settings.

## Depth and attachment checks

The terrain visibility test pads both sides of the projected bounds by one
pixel. Only corner footprints can select the finest Hi-Z level. The builder
keeps that level in shared memory and stores just the reachable corners.
Check the padding and mip selection together if either shader changes.
The buffer layout and allocation size stay the same.

On Vulkan and Direct3D, compare packs made with
`PERLIN_BUILD_DEPTH_GATHER=ON` and `OFF` on the same driver. Verify the
selected pipelines in a capture first. Missing variants and safe mode use
scalar depth reads. Check geometry edges at native resolution, temporal
jitter, odd window sizes, resizing and underwater distortion. Compare
visibility, image differences and GPU timestamps separately. One gather
returns four values, so fewer shader instructions alone cannot establish
a bandwidth or frame time improvement.

For Java shader packs on Vulkan and D3D12, capture a clear followed by a
shadow or depth snapshot. With matching render targets the destination
inherits the clear value. Verify that sampling it after a draw to the
source still returns the original value. A populated source or a storage
image must keep the physical copy.

## CI

With the usual Perlin test configuration and matching Conduit build:

```
ctest --test-dir build --output-on-failure --no-tests=error
ctest --test-dir build --output-on-failure --no-tests=error -R 'renderer_round[789]_selftest|shader_fast_paths_selftest|performance_gate_selftest|terrain_cull_cpu_selftest|gpu_terrain_selftest'
```

The portable tests verify timing acceptance and expiry, dirty upload byte
contents, worker execution, retirement eligibility and mathematical sampling
conditions. They are not GPU pixel comparisons. Conduit's separate native
GPU tests cover descriptor-table snapshots, queue dependencies and fused
versus separate passes through GPU readback. See its GPU regression guide.

## Real performance gate

On the same physical machine and driver, prepare identical copies of your
benchmark profile and assets for the two versions. Keep all graphics settings
identical; disable vsync, FPS caps, adaptive resolution and frame generation.
Interleave at least three runs of each build (reverse order every other pair),
using the same duration, seed and camera path, for example:

```
Perlin --benchmark 60 --benchmark-seed 42 --benchmark-out before1.json
```

Repeat for each separate report. To compare:

```
python tools/performance_gate.py --baseline before1.json before2.json before3.json --candidate after1.json after2.json after3.json
```

The gate compares the medians of real average FPS, slowest 1% and 0.1% FPS,
and p99 frame time, with a default 5% regression allowance. Exit codes: 0
passes, 1 regression, 2 invalid comparison. It rejects mismatched reported
settings, lower granted/effective distance, dynamic resolution, focus loss,
unfinished shaders, safe mode, and substantially lower mesh counts. It cannot
check unreported settings, driver changes, identical visible geometry or
visual equivalence. Keep PIX captures and screenshot references as separate
regressions. No timing threshold is imposed on shared virtual CI runners.

A fully bindless Perlin material renderer is not introduced by the Conduit
sampled texture table API; the current terrain array atlas remains in use.
Native GPU validation and actual before/after performance measurements are
still required.
