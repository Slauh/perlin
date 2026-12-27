# Motion Blur

Motion Blur controls the exposure of camera and object motion. Hand Motion Blur controls the shorter exposure for first-person movement. The HUD is drawn afterward. The 15% setting keeps the original spread calibration.

## How the depth shortcut works

The built-in D3D12 and Vulkan paths can use two small render targets during long camera turns with translation. The optimization requires at least 75% intensity and a world target at least 720 pixels tall. The scheduling estimate never changes the shutter or its sample count.

1. The GPU finds the minimum and maximum reversed depth in each 16 × 16 tile. A partial tile repeats the last valid texel. A tile with a known large discontinuity can immediately report the full range.
2. The GPU checks three neighborhoods in one pass. Red covers 5 × 5 tiles, green covers 5 × 3 and blue covers 3 × 5. Each requires a depth spread of at most 7.2% and minimum depth of 0.0001. This leaves rounding margin before rejection begins at 7.5%.
3. Pixels can skip individual depth checks when the full neighborhood qualifies, or when a narrower neighborhood qualifies and contains the whole curved sweep. Color taps, weights, linear-light conversion and screen-edge checks stay the same. A missing mask or failed depth test keeps the normal per-sample path.

Two surrounding tiles cover 32 pixels per axis. The maximum tap distance of 24 pixels plus 24% bend stays under 30 pixels. The short axis of either narrower neighborhood has a 16-pixel margin. Update these bounds together if the curve changes.

## Scheduling

At most once every 24 device frames, an eligible frame copies the mask to a readback buffer. At 1080p this is 120 × 68 RGBA8 texels plus row padding. After the frame slot completes, the CPU checks up to 32 × 18 red-channel values. Below 20% coverage, both depth passes are skipped until the next probe. Coverage of at least 30% enables them again. No second copy is submitted while a probe is pending.

The estimate can lag a scene change or miss directional opportunities. It controls scheduling only. Every visibility test uses current-frame depth. If the readback buffer cannot be allocated, the renderer keeps the existing policy.

## Moving actors

The CPU computes camera scale factors once per frame. On the first active frame it initializes the entire velocity texture. Later frames clear only the rectangle occupied by the previous set of moving actors and upload the bounding rectangle of the old and new regions. Frames with no actors leave the previous bounds intact so the next update removes stale movement. The texture uses the same 6 × 6 pixel cells, depth intervals and priority rules.

At 1080p the full texture is 320 × 180 cells or 230,400 bytes. A 64 × 48 cell update takes 12,288 bytes with 256-byte row alignment. This example saves 94.7% of the transfer. Widely separated actors can still require the whole texture.

## Verification

Rebuild the client and shader pack together. On D3D12 and Vulkan, compare identical camera paths at fixed frame intervals, including blur_range, blur_mask, blur and the occasional copy. Switch between open terrain and dense foliage, then resize during a probe. Check moving actors after a pause and verify that old locations no longer contribute motion.

The table compares the previous Motion Blur archive with this source on Mesa llvmpipe using translated shader functions, synthetic depth and random color. Each implementation ran 24 interleaved timed sequences at 100% strength with a simulated 60 Hz shutter and one mask probe. Numbers are median blur times in milliseconds. Actor uploads and the rest of the frame are excluded.

| Scene | 1080p previous | 1080p updated | 720p previous | 720p updated |
| --- | ---: | ---: | ---: | ---: |
| Fast combined turn and translation on a slope | 120.03 | 114.64 | 42.31 | 39.89 |
| Open field with scattered foreground | 118.07 | 117.74 | 37.80 | 38.00 |
| Smooth depth gradient | 115.40 | 110.48 | 43.72 | 38.64 |
| Lateral movement and turn across depth bands | 131.52 | 131.53 | 42.82 | 42.91 |
| Sprinting and turning across alternating blocks | 129.71 | 130.13 | 42.61 | 43.78 |
| Dense thin edges | 63.84 | 64.29 | 27.93 | 27.90 |

The last three scenes had zero mask coverage. They retain the previous per-sample shader between probes. The slower measurements include a 2.7% increase for alternating blocks at 720p. Small timing differences vary between runs. Software timings cannot establish native GPU cost or whole-game FPS.

The translated shader matched the reference RGB values in 500 mixed-edge cases, including depths near the updated cutoff. A separate CPU simulation compared the partial updates with complete velocity grids over 5,000 frames. Native client and shader-pack builds remain unverified.
