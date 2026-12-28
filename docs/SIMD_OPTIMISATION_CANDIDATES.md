# SIMD optimisation candidates

A survey of Perlin's own CPU code for places where SIMD (SSE2/SSE4.1/AVX2 on x86-64,
NEON on ARM64, `simd128` on wasm) can remove scalar per-element work. Third-party
code that already ships SIMD (Molang's `src/simd/*` kernels, zlib, miniz,
libdatachannel, FFmpeg, stb) is not listed except as context.

## What is SIMD today

A search for intrinsics (`immintrin`, `emmintrin`, `arm_neon`, `_mm_`, `vld1`, ...)
finds only three first-party files:

- `src/world/level/chunk/ChunkSection.cpp:15-63` - `SwapOrder` 8x8 `uint16_t` transpose.
- `src/client/systems/gfx/MeshPlaneChannels.hpp:14-43` - `ContinueChannels` (6x `int16_t`
  affine-continuity test for greedy face merging).
- `src/client/systems/resources/AnimationFrame.hpp:29-54` - `UpdateAnimationFrame`,
  **NEON only**; every x86 build runs the scalar loop at lines 56-76.

Molang's batched expression evaluator (used by particles and animations) has its own
runtime-dispatched kernels (SSE2/SSE4.1/AVX/AVX-512/NEON/wasm); Perlin's glue around
them is scalar (see #21).

### Target notes

- Baseline x86-64 (MSVC) is SSE2. `_mm_*` SSE4.1/AVX2 intrinsics need `/arch:AVX2` or a
  runtime `__cpuid` dispatch, so SSE2 kernels are the portable x64 target and AVX2 is
  an optional second tier.
- GCC/Clang Release builds compile with `-march=x86-64-v2` (SSE4.2 + POPCNT) by default
  (`cmake/PerlinCompilerOptions.cmake:24,49-59`), so `popcnt`/SSE4.1 are free there.
- Web builds pass `-msimd128` (`cmake/PerlinCompilerOptions.cmake:49-51`); ARM64 has
  NEON. A shared `Simd.hpp` wrapper (or `#if` blocks like the existing three files)
  would keep the three targets aligned.

## Measured prototypes

Three representative kernels were implemented in a scratch harness
(`C:\perlin-build\simd-bench\bench.cpp`, MSVC 19.44 x64, `/O2 /arch:SSE2`,
AMD Ryzen 5 3600) and checked for bit-exact output against the scalar code:

| Kernel (file) | Scalar | SSE2 | Speedup |
|---|---|---|---|
| `PremultiplyRgba` 1M RGBA pixels, random alpha (`Premultiply.hpp:10`) | 2.02 ms | 0.63 ms | **3.2x** |
| `FrustumVisible` 4096 AABBs x 4000 (`FrustumPlanes.hpp:9`) | 241.5 ms | 54.0 ms | **4.5x** |
| `SnappyCompress` 1 MiB packet-like payload (`BatchCodec.cpp:15`, SIMD match length) | 1.98 ms | 1.64 ms | **1.21x** |

The premultiply prototype uses only SSE2 (`pmullw` + `(t + 1 + (t>>8)) >> 8` is the
exact `floor(t/255)` for `t <= 65152`), so it is usable on the MSVC baseline. The
frustum prototype keeps planes in SoA form (two `__m128` groups of three planes) and
reproduces the scalar `maxDistance` expression and its `< 0` (NaN-rejecting) test
exactly; it keeps `FrustumPlaneMask`'s `unknown` (NaN) bits separately.

## Candidates, highest impact first

Effort: S = a few lines, M = one helper file, L = needs layout change or dispatch.
"Hot" is where the loop runs: **frame** = every rendered frame, **tick** = 20 Hz game
tick, **load** = pack/world/chunk load, **net** = per packet.

### Frame-rate CPU work

1. **`AnimationFrame::UpdateAnimationFrame` - add an SSE2/AVX2 path (S, frame/tick)**
   `src/client/systems/resources/AnimationFrame.hpp:29-76`. Only `__ARM_NEON` is
   vectorized. On x86 the 4-channel Q24 blend + "nearly transparent sample" rule runs
   per pixel (4 channels each). Used by every animated block tile
   (`BlockLibrary::PollAnimation`, `BlockTiles.cpp:644`), UI icon playback
   (`UiBackend.cpp:839-847`), entity textures (`EntityRenderer.cpp:295`) and held items
   (`ItemModels.cpp:590`). The NEON code shows the exact algorithm; an SSE2 version
   can do 4 pixels per iteration with 16-bit multiplies and the same rounding (the
   weights fit `uint32_t`, see the comment on `one` at line 25). High value because
   the same hot function runs for every animated tile at 20 Hz.

2. **Frustum plane tests - process 6 planes at once (S/M, frame, measured 4.5x)**
   `src/client/systems/gfx/FrustumPlanes.hpp:9-23` (`FrustumVisible`), `:26-45`
   (`FrustumPlaneMask`), `:47-60` (`FrustumVisibleMasked`). Callers per frame include
   `ChunkSelection.cpp:197,221,253`, `Culling.cpp:885-894`, `NearStreamGrid.hpp:147`,
   `MeshScheduling.cpp:40`, `SkyGeometry.cpp:338,477`, `WeatherRenderer.cpp:300`.
   Keep planes in SoA (`px[6],py[6],pz[6],pw[6]` padded to 8) next to `Frustum` and
   select the positive vertex with blends of `x0/x1` by the plane sign. `movemask`
   answers the visible/outside test. Preserve the NaN contract of
   `FrustumPlaneMask` (`unknown` bit for unordered `minDistance`).

3. **CPU entity skinning loop (M/L, frame)**
   `src/client/systems/entity/EntityDraw.cpp:446-476`: per quad, `glm::mat3(m) * n`,
   four `glm::vec4(m * sv[k])` transforms, then packing position/colour/UV. Runs every
   frame for small models by design (`RenderContextRhiSkin.cpp:20-25` prefers the CPU
   path while the per-frame budget allows, and `UiReportCpuSkin` measures it). SSE2/AVX
   can transform 4 vertices with one matrix load per quad (transpose the matrix once),
   scale/offset UVs with two `mul+add` vectors, and write the 24-byte `SkinVertex`
   outputs; the normal transform reuses the same matrix.

4. **`Tessellator::AddQuad` corner packing (M, frame)**
   `src/client/systems/gfx/Tessellator.cpp:437-539` (packing loop at 486-518). Every
   visible face of the chunk mesher and entity/block models passes through here:
   `PackColor` (clamp `float*255+0.5` to bytes) per corner, UV tile math
   (`(uv*kTiles - column - kInset)/kSpan`), `PackLight`, and `sameColor`/`sameLight`
   dedup. Four corners fit in one `__m128` each for position (x,y,z,0) and UV; packing
   can be done with `cvtps_epi32` + `packus` style sequences. The per-quad index
   emission (526-537) is branch-light and could stay scalar.

5. **`Geometry.cpp` cube/quad transforms (M, frame)**
   `src/client/systems/attachable/Geometry.cpp:498-501` transforms 8 cube corners with
   `cubeM * vec4(...)`; the 6 face normals at `:586` call `glm::normalize(mat3(cubeM) * n)`;
   `BuildMesh` polys at `:936-944` transform 4 points and 4 UVs per polygon. Runs per
   entity / block-entity whenever the pose changes (`BuildMesh`). SSE2 can do 4 corners
   at once with a transposed matrix (two `__m128` for x/y, z/w or 4 loads); normal
   transform is the upper 3x3 of the same matrix. `BuildSkin`'s `KeepApart`
   (`:987-1002`) is a smaller sibling.

6. **Lightmap builders (S/M, frame)**
   `src/client/systems/gfx/Lightmap.cpp:30-62` (`BuildLightmap`) and
   `src/client/systems/gfx/BedrockLighting.cpp:121-165` (`BuildBedrockLightmap`,
   `ApplyVision` at `:48-56`). Both compute 16x16 = 256 RGBA texels with per-texel
   float colour math (clamp, cubic "not gamma", night vision, gamma) and byte packing.
   Vectorise across the inner `block` loop (4x SSE / 8x AVX): the ramp is a fixed
   16-float table (`kDimensionRamp`), the per-sky terms are loop-invariant.

7. **Terrain upload centre/bounds and translucent sort keys (M, frame on mesh rebuild)**
   `src/client/systems/renderer/gpu/terrain/ChunkUploads.cpp:211-231` (quad centre +
   AABB from 4 `QuadSources` vertices), `:300-337` (per-run bounds over quad batches),
   `:396-400` (`SortQuads` `dx*dx+dy*dy+dz*dz` per translucent quad). Four vertices of
   a quad are contiguous in the index pattern; SSE can load 4 `Vertex` positions
   (stride 48 bytes, use `set_ps`/loads or gather) or work over `sc.centers` (SoA
   xyz triples) 4/8 quads per iteration with `sub/mul/add` and `hadd`. The same
   distance-key vectorisation applies to
   `TranslucentSort.hpp:119-150` (`SortQuadDistances` bucket counting at `:130-134`).

8. **Terrain vertex packing and layout probing (M/L, frame on mesh rebuild)**
   `src/client/systems/renderer/gpu/terrain/TerrainVertexPacking.hpp:44-53`
   (`CheckHalfTerrainLayout`/`HalfUv`/`HalfPosition` scan every vertex with bit
   tricks; can test 4/8 floats per iteration) and `TerrainGather.hpp:15-100`
   (`GatherTerrainBytes`, `GatherFixedTerrainVertices` copy 4 vertices per quad with
   scalar `memcpy` loops; `PackValidatedHalfUv/Position` at
   `TerrainVertexPacking.hpp:59-80` are per-vertex bit moves). `GatherFixedTerrainVertices`
   with a fixed `Bytes` can do 16/32-byte vector copies, and the MikkTSpace-free
   half conversion can convert 4 floats at once.

9. **`UiBounds.hpp` UI mesh bounds (S, frame)**
   `src/client/systems/renderer/gpu/passes/UiBounds.hpp:8-32` (`ScalarSphere`) and
   `:34-72` (`UiSphere`, already 4-way unrolled scalar). Min/max and max squared
   distance over `UiVertex` positions scream for SSE2: `minps`/`maxps`, then `subps`,
   `mulps`, `addps` + horizontal max. `UiSphere`'s 4 independent accumulators map
   directly onto the 4 SSE lanes (load 4 `UiVertex` x/y/z with 3 unaligned loads per
   vertex group of 4, or de-interleave once).

10. **Audio mixing and resampling (M, real-time audio thread)**
    `src/client/systems/audio/AudioEngine.cpp:432-644`. The steady-voice path
    (`:448-520`, interpolation loop `:486-497`), the stream path (`:574-625`, loop at `:603`) and the final
    `NormalizeStereo + master` loop (`:638-644`) run for every output frame (48 kHz).
    The interpolation kernels are per-sample scalar float math on `int16_t` sources;
    an AVX2 gather (or SSE2 with precomputed 4-lane index/fraction vectors, keeping
    `cursor` as double but stepping 4x) can do 4-8 output frames per iteration. The
    final gain loop is trivially vectorisable (4 frames = 8 floats) and needs no
    dispatch: `_mm_mul_ps` by `master`, clamp.

11. **Entity emissive split / colour masks (M, texture decode workers)**
    `src/client/systems/entity/TextureDecodes.hpp:19-35` (`SplitEmissive`) scans
    `body.pixels` alpha per pixel, copies the whole texture when the first partially
    transparent pixel appears, then writes per-pixel alpha into `body`/`eyes`. Runs on
    the decode worker per entity texture (`EntityDraw.cpp:321`). SSE2: 16 pixels per
    iteration compare alpha `!= 0 && != 255` with `pcmpeqb`/`movemask` for the fast
    "binary alpha" case, then a vector copy/select pass. Similar loops exist in
    `EntityDraw.cpp:60-70` (colour mask bake).

### Texture / image / UI processing

12. **RGBA premultiply everywhere (S, measured 3.2x, load/frame)**
    `src/client/ui/draw/Premultiply.hpp:10-36` (`PremultiplyRgba`) and its siblings:
    `src/client/ui/UiBackend.cpp:41-51` (`Premultiply`), `:409-414` (grayscale), `:845` (`PlayIcons`),
    `src/client/systems/renderer/gpu/context/RenderContextRhiWorld.cpp:71-79`
    (`UploadCrosshair`), `src/client/systems/input/TouchControlsRender.cpp:345-355,408-417`.
    The same `(c*a + 127)/255` loop is copy-pasted in several places; one SSE2 helper
    (measured exact and 3.2x faster on 1M pixels) fixes all of them. UI uploads and
    font-atlas band uploads call `PremultiplyRgba` for every icon/font dirty rect
    (`UiBackend.cpp:229-251`, `:300-303`).

13. **Icon tinting / overlay blending (S/M, load-time per icon bake)**
    `src/client/systems/sprites/ItemIcons.cpp:43-49` (`Multiply`: float rgb scale with
    clamp), `:333-341` (alpha-over blend of overlay tile, float `al = a/255` and three
    channel blends); `src/client/systems/sprites/UiAssets.cpp:703-717` (leather dye
    colour with `a == 0` skip / `a >= 128` scale); `GrassSideBase.hpp:14-22`
    (`TintGrassSideBase`); `src/client/systems/blocks/BlockTiles.cpp:239-257`
    (`SeeThrough`, `PartlyClear` alpha scans, `MakeOpaque`).
    All are 16x16..64x64 RGBA tiles; SSE2 `pmullw`/`pmulhuw`/`packus` handles 4-8
    pixels per iteration. `PartlyClear`'s `partly += a > 20 && a < 235` count is a
    `pcmpgtb` + `psubb` sum.

14. **`ResampleFrame` box filter (M, load-time HD resource packs)**
    `src/client/systems/blocks/BlockTextureResample.hpp:8-83`; the downscale branch
    (`:44-77`) accumulates `r,g,b` weighted by alpha and `a` in `double` per source
    pixel for each destination pixel. Used when a pack texture is larger than the
    atlas tile (`BlockTiles.cpp` `ResampleFrame` in `StoreTile`). SIMD can accumulate
    8-16 source pixels as `int32` (`pmaddwd` with alpha broadcast) per destination
    pixel; the divide stays scalar.

15. **Glyph page rasterisation (S/M, load-time when a font page is built)**
    `src/client/ui/TenFont.cpp:345-365`: per-glyph `stbtt` alpha bitmap expanded to
    RGBA (`px[0..2]=255`, `px[3]=sharpen ? clamp(3a-224,0,255) : a`). `sharpen` is
    `pmullw`/`psubw`/`packus`; the gray path is just alpha with a constant 0xFFFFFF
    fill (SSE2 `punpck` with `0x00FFFFFF`). `McFont.cpp:507-521` (`FromGlyphPage`) does
    a per-cell ink scan (alpha `!= 0` bounds) every time a glyph page glyph is first
    used; `pcmpeqb` + `pmovmskb` finds row bounds quickly.

16. **Custom shader texture conversion (M, load-time)**
    `src/client/systems/renderer/gpu/pack/Textures.cpp:260-286`: per-texel
    read → float → optional BGR swap/gray expand → half/unorm16/unorm8 with
    `lround(clamp(v)*255)`. Common shader-pack inputs (RGBA8→RGBA8 copy, RGBA8→RGBA16F,
    R8→RGBA8 expansion, RGB→RGBA with A=1) are SIMD-able (`cvtps_epi32`, `packus`,
    half conversion); keep the generic scalar tail for exotic formats.

17. **Cloud mask conversion (S, load-time)**
    `src/client/systems/renderer/LevelRenderer.cpp:177-190`: two passes over the cloud
    texture alpha channel (`min`/`max` then per-pixel threshold conversion for both
    alpha and red masks). SSE2: 16-byte `min`/`max` reductions, then `pcmpgtb`
    thresholds + `por` with `0xFFFFFF00` style masks.

### World, networking, chunk decoding

18. **Snappy match length (S, net; measured 1.21x overall)**
    `src/network/bedrock/BatchCodec.cpp:58-60`:
    `while (pos + len < end && in[cand + len] == in[pos + len]) len++;`. Replace with
    SSE2 `pcmpeqb` + `movemask` + `bsf` over 16 bytes (32 with AVX2). `SnappyCompress`
    is on the Bedrock batch encode path (`:255`). `load(pos)` 4-byte little-endian
    loads at `:45-48` are also remade per probe; keep them as plain loads (they
    compile to single `mov`s now). A measured prototype (exact output) took the 1 MiB
    batch from 1.98 ms to 1.64 ms.

19. **Chunk palette unpacking / packing (M, net)**
    `src/world/level/chunk/ChunkCodec.cpp:27-54` (`ExpandPackedIndices<Bits>`) unpacks
    4096 indices word by word (1,2,3,4,5,6,8,16 bits) for every Bedrock sub-chunk
    storage; `:420-427` (`Expand`) resolves 4096 palette entries per cell; `:436-448`
    (`PackWords`) packs them back. SIMD: shift+mask sequences for 4/8/16-bit (128-bit
    shifts), `pshufb` LUT for 1/2-bit, AVX2 gather or 16-bit table LUT for palette
    resolution; the `highest` scan at `:44-51` is a `pmaxuw` reduction. `ParseStorage`
    receives the packed words straight from the network (`Chunks.cpp:388`,
    `DecodeSubChunkBodies`).

20. **`Cells16` palette operations (M, chunk ingest/mesh)**
    `src/world/level/chunk/ChunkSection.cpp:83-90` (`Widen`: `out[i] = palette[narrow[i]]`),
    `:187-197` (`CopyOut` for runs <4096), `:198-208` (`AllZero`), `:210-223` (`Equals` mixed-palette compare),
    `:258-275` (`FromWire` scans `liquidCells` with `std::any_of`). `Widen` is a
    4096-entry palette gather; `pshufb` for palettes <= 16 (common: 1-4 bits) or an
    AVX2 `gather_epi32` for wide palettes; the liquid scan is a `pcmpeqw`/`pmovmskb`
    test over 8 cells at a time; `AllZero` (`:198-208`) already uses `memcmp`.

21. **Molang glue around the SIMD kernels (M, tick/frame when particles/animations run)**
    `src/client/systems/particle/DataParticles.cpp:918-1000`. The expression batches
    (`EvaluateColumns`, `g.graph->Run`) are already SIMD inside Molang, but the
    per-particle `gather` loop (`:918-947`), the curve evaluation at `:993-998`
    (`t = input[k]/range[k]`, `CurveValue` with a lambda per particle) and the
    `std::copy_n(column(id), n, ...)` at `:1008` are scalar. Curves are evaluated for
    every particle every tick; vectorising the `t` computation and the linear/step
    curve types is straight-line float math; the gather stays scalar (pointer-chasing
    over emitters).

22. **Java chunk-section equality (M, net)**
    `src/world/level/Chunk.cpp:24-49` (`SectionEquals`, 4096 cells, wire order x,y,z vs
    stored y,z,x, palette lookup on both sides) and `:51-63` (`BiomeSectionEquals`).
    A SIMD transpose + compare (the existing `SwapOrder` in `ChunkSection.cpp:15-63`
    already shows the 8x8 `uint16_t`/byte pattern) turns the compare into
    `pcmpeqw`+`pmovmskb` on 16 cells per iteration; for narrow-palette sections,
    expand into 16-bit lanes and compare.

### Smaller / opportunistic

23. **`PackColor`/`PackLight` helpers (S)** `Tessellator.hpp:50-64`: used across
    hot loops (`AddQuad`, `ChunkUploads`, `PackRGB` in weather). Pack four floats to
    four bytes with `cvtps_epi32` + `packus_epi16` when a caller has 4 colours/UVs
    (see #4).

24. **PCM / WAV / FSB conversions (S, load-time)** `src/client/systems/audio/Decode.cpp:79-90`
    (PCM16 copy, PCM8 `(x-128)*256`), `:164-180` (WAV PCM16/PCM8/float32→int16 with
    clamp), `:202-213` (FADPCM frames): the PCM16 copies are `memcpy`s (compiler
    already inlines SIMD moves), PCM8→S16 is `psllw` on bytes, float32→S16 is
    `mulps 32767` + `cvtps_epi32` + `packssdw` (note: scalar uses `clamp(f,-1,1)*32767`
    truncated to int16; keep the same rounding).

25. **String helpers (S, per frame for chat/HUD text)** `src/util/Strings.hpp:75-96`
    (`StripFormatting` scans bytes for `0xC2 0xA7` pairs / `0xA7`); can scan 16 bytes
    per iteration with `pcmpeqb` and a shifted compare, `movemask` to locate hits.
    `FormatCodes.cpp` / `TextTokens.cpp` run equivalent scans per text run.

26. **`Chunk::AnyLiquid`-style scans (S)** `Chunk.cpp:30-33` and `ChunkSection.cpp:210-223`:
    same `any_of` over 4096 `uint16_t`/bytes; a small `simd::AnyNonZero` helper covers
    them.

## Notes on making this maintainable

- Put portable wrappers in one header (e.g. `src/util/Simd.hpp`) with tiny
  SSE2/NEON/wasm128 implementations and scalar fallbacks, mirroring the pattern of
  `MeshPlaneChannels.hpp`; keep the existing three hand-written blocks or migrate them.
- Follow Molang's runtime-dispatch approach for AVX2/AVX-512 kernels (compile-time
  selected per CPU) instead of requiring `/arch:AVX2` everywhere; SSE2 is the only
  isa extension guaranteed on the MSVC x64 baseline.
- Every SIMD kernel in the prototype above was verified bit-identical to its scalar
  counterpart; keep that check as a unit test (the existing tests for
  `ChunkSection`, `Tessellator`, `AnimationFrame` etc. are scalar-vs-expected and
  would catch rounding drift).
