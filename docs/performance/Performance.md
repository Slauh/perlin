# Previous release measurements (R1)

See [R2.md](R2.md) for the updated source and the follow-up on translucent sorting.

The comparison uses the supplied December 30 source snapshot. Its ZIP has SHA-256 digest
`ee0201bbe95ae1f978f6e8bfe34b2a5b3877f0529f643b971a707c0bbe656218`.

## What changed

- Terrain selection stores up to 64 visible sections per column in one mask. Larger meshes use additional words in mesh order. Only meshes using the Metal depth grid allocate the per-section depth metadata. This adds one vector descriptor per chunk and a separate allocation for meshes using that grid.
- Java shader shadows reuse the expired run cache as radix-sort workspace on large lists. CPU shadow collection skips a world scan when GPU processing leaves no CPU layers. The late terrain compute pass skips a previously accepted record when depth rejection is inactive.
- Terrain uploads skip redundant initialization and identity permutation walks. Quad indices are generated in pairs. Translucent sorting uses independent counters for adjacent keys. Particle critical emitters retire in one stable pass.
- Block mesh reads specialize single cells and full rows. Mixed biome data uses exact 4×4×4 samples or a repeated XZ plane only after every source byte matches. Irregular data keeps full resolution. The client, mesh reader, serialization and Perlite share the same layouts.
- Chunk palette writes use SSE2 on supported machines with a portable fallback. Plain block encoding uses a 128 KiB per-thread lookup table in place of 256 KiB. Region snapshots and biome neighborhoods reduce map lookups under the shared lock.
- Perlite scores newly queued generation requests and invalidates earlier scores after a viewer or priority change. The queue retains vector capacity for reuse. Selection still uses the original partial sort and FIFO fallback.

## Results and limitations

The tests ran on a shared Linux x86-64 Xeon Platinum 8573C environment with GCC 14.2, C++23 and -O3. Timed processes were pinned to logical CPU 2. Seven paired rounds alternated executable order. Each frame-work fixture records 301 wall-clock samples of a batch, divided by its repetition count. The table gives the median of the seven medians and the median of the seven p99 values. Values are in nanoseconds per operation. [CpuRuns.csv](CpuRuns.csv) contains all round summaries.

These measurements cover individual CPU operations. They cannot establish game FPS, 1% lows, GPU time, visual equivalence, or process RAM and VRAM use. Shared-host scheduling makes tail samples noisy. The translucent sort median fell by about 13%, while its p99 rose by about 9%. Individual p99 values overlapped substantially. Terrain distance sorting and mixed-height selection showed little change in the final series. Mixed-height selection was slower in some earlier trials.

| Fixture | Original median | Updated median | Original p99 | Updated p99 |
|---|---:|---:|---:|---:|
| `pack_1` | 2760.2 | 134.1 | 14949.0 | 597.6 |
| `pack_2` | 1845.8 | 209.8 | 8022.0 | 1711.6 |
| `pack_3` | 751.9 | 319.6 | 3256.0 | 2048.9 |
| `pack_4` | 1666.4 | 157.5 | 7046.8 | 1231.5 |
| `pack_5` | 805.5 | 429.2 | 5343.9 | 2651.8 |
| `pack_6` | 864.4 | 353.8 | 4360.4 | 2072.6 |
| `pack_8` | 1476.0 | 124.4 | 9081.6 | 147.8 |
| `pack_16` | 927.3 | 435.5 | 6147.3 | 2437.6 |
| `biome_store` | 1428.1 | 109.5 | 21914.7 | 115.3 |
| `biome_match` | 950.9 | 90.5 | 3623.0 | 101.7 |
| `biome_write` | 2710.0 | 1003.0 | 14778.4 | 4128.1 |
| `plane_store` | 1426.6 | 220.1 | 5111.3 | 971.7 |
| `dense_store` | 1428.4 | 291.6 | 4701.3 | 1893.2 |
| `dense_match` | 933.8 | 269.7 | 3857.2 | 1860.2 |
| `biome_neighbors` | 96.5 | 33.3 | 590.2 | 280.7 |
| `liquid_0` | 158.4 | 1.3 | 684.5 | 1.4 |
| `liquid_1741` | 158.6 | 39.2 | 713.1 | 55.3 |
| `liquid_4096` | 167.5 | 94.3 | 863.5 | 342.4 |
| `uniform_match` | 4630.0 | 126.7 | 14570.1 | 789.1 |
| `snapshot` | 45668.5 | 10294.8 | 139933.5 | 43265.8 |
| `mesh_flat` | 1900.1 | 210.0 | 7066.2 | 1527.0 |
| `mesh_mixed` | 1899.7 | 1016.6 | 6580.8 | 4169.6 |
| `mesh_wide` | 954.9 | 108.8 | 3458.3 | 179.9 |
| `terrain_distance` | 157700.5 | 156273.5 | 425098.0 | 404114.5 |
| `translucent` | 34989.0 | 30292.2 | 118057.2 | 129117.8 |
| `shadow_8192` | 683922.5 | 95224.0 | 1342311.5 | 272207.5 |
| `quad_8192` | 58826.8 | 15156.5 | 96535.1 | 31627.2 |

The shadow fixture shuffles 8,192 ranges on 23 pages and changes input order on every iteration. The quad fixture writes 8,192 quads to an unaligned buffer. The distance sort uses 8,192 records. The translucent fixture sorts 4,096 distance keys with ties. Mesh reads, region snapshots and palette encoding each process 4,096 cells. Liquid tests vary the position of the first nonzero cell, with 4096 representing an empty layer.

### Queue and visibility tests

These separate tests execute a reference and the updated implementation in the same process, in that order. Times below are medians across the seven rounds, in milliseconds for the whole fixture. The queue compares exact batches, dropped requests, remaining order and sizes over 600 steps. Visibility compares order-sensitive checksums over 100 passes through 4,096 columns with synthetic predicates. Its scratch column counts vector capacity only.

| Fixture | Original ms | Updated ms | Original scratch | Updated scratch |
|---|---:|---:|---:|---:|
| Stationary queue | 20.292 | 15.794 | — | — |
| Moving queue | 9.094 | 6.599 | — | — |
| 24 sections | 70.907 | 16.692 | 512 KiB | 0 |
| 0–96 sections | 33.301 | 32.883 | 1 MiB | 32 KiB |

### Section memory

Estimated bytes from ChunkSection::Bytes for one section with mixed biomes and no block arrays. The estimate excludes allocator overhead and shared-pointer control blocks. Multiple sections can share storage, so these numbers should not be multiplied by the number of loaded sections to estimate total savings.

| Layout | Original | Updated |
|---|---:|---:|
| 64 exact samples | 4,208 | 176 |
| Repeated XZ plane | 4,208 | 368 |
| Full resolution | 4,208 | 4,208 |

## Reproduction

Run the following from the updated source root on Linux with GCC. The argument is a separate, unmodified checkout of the supplied source. Omit it for an updated-only run. Select an available CPU if logical CPU 2 is unavailable.

```bash
ROUNDS=7 taskset -c 2 bash tools/RunFrameWorkBench.sh /path/to/original/perlin-main
```

All compared checksums matched. The standalone checks also compare encoded bytes at each supported bit width, mesh rows, biome round trips, snapshots across missing and negative chunks, stable quad ties, staging order, shadow merges and queue behavior. The 96-chunk terrain fixture reported zero mismatches across 27,760,200 tile checks. The bucket fixture returned matching cached and uncached checksums. These two existing fixtures do not execute the modified Slang shader.

GCC compiled the world, codec, Perlite chunk and queue code here. The standalone fixtures completed under AddressSanitizer and UndefinedBehaviorSanitizer with leak detection disabled because this host does not support LeakSanitizer under tracing. GCC warned about the existing overlapping-read memcmp in SectionBlocks::FromWire during sanitizer compilation. No sanitizer violation was reported. The new GoogleTest cases were exercised separately with assertions. The complete GoogleTest targets, full client, shader compiler and live graphics backends were unavailable. The environment lacks CMake, GLM, Glaze, Conduit, Slang and a GPU device. Renderer integration, particle behavior, Windows and Metal still require native verification.

Use the built-in [game benchmark](../benchmark.md) for a hardware comparison with the same renderer, world seed, resolution, render distance, shader pack and visual settings. The game benchmark replaces its dedicated benchmark world. Compare real rendered frames with frame generation disabled.
