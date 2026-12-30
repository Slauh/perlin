# Bedrock Dedicated Server 1.26.71.1 comparison

This is a small, site-selected sample of 24 chunks across seeds 1, 17, 42 and 12345. It cannot establish a percentage for the whole game. The [raw counts](BdsResults.json) identify every seed and chunk.

## Generation

The comparison checks the primary block identifier at each coordinate. It omits state permutations, secondary layers, block entities, loot, lighting, ticks and mobs. Empty space contributes heavily. The non-air column restricts the comparison to positions occupied in BDS. An exact chunk matches every primary identifier.

| Dimension | All positions | BDS non-air | Exact chunks |
| --- | ---: | ---: | ---: |
| overworld | 1,367,866/1,376,256 (99.39%) | 470,936/478,575 (98.40%) | 0/14 |
| nether | 162,970/163,840 (99.47%) | 121,703/122,479 (99.37%) | 3/5 |
| the_end | 327,680/327,680 (100.00%) | 47,619/47,619 (100.00%) | 5/5 |
| All | 1,858,516/1,867,776 (99.50%) | 640,258/648,673 (98.70%) | 8/24 |

## Construction markers

For each recorded site, count the positions that contain a selected construction material in either world. A match requires the same block identifier in both worlds. This penalizes extra and missing blocks. These markers cover portions of structures, and the pillar and bastion account for most of the positions.

| Site | Matching marker positions |
| --- | ---: |
| major structure sites | 13,144/15,646 (84.01%) |
| shipwreck | 225/226 (99.56%) |
| fortress | 556/556 (100.00%) |
| village | 192/2,111 (9.10%) |
| ruined portal | 177/178 (99.44%) |
| bastion remnant | 6,843/7,424 (92.17%) |
| end pillar | 5,151/5,151 (100.00%) |

On the original three village chunks the construction score rose from 34/1,044 to 151/773. Six additional captures in the same village produced 41/1,338. The new layout still approximates road selection, height transitions and house pools. Bastion pieces use approximate pool weights.

## Terrain features

The same union method applied to selected materials measures placement in the sampled chunks.

| Feature | Matching positions |
| --- | ---: |
| end stone | 42,435/42,435 (100.00%) |
| end chorus | 32/32 (100.00%) |
| nether vegetation | 326/511 (63.80%) |
| nether surface materials | 10,037/10,200 (98.40%) |
| overworld ore blocks | 4,884/5,217 (93.62%) |
| overworld vegetation | 75/1,161 (6.46%) |
| overworld aquatic vegetation | 615/1,654 (37.18%) |
| overworld cave decoration | 158/678 (23.30%) |

## Runtime checks

The flat seed-42 single pulse matched 144 of 144 values across 24 ticks. A separate offset pulse train matched 288 of 288 values over 48 ticks. This covers four repeater delays, a lamp and dust for one input pulse. See the circuits observation fixture and server_redstone_test.cpp. The interactions fixture records additional server behavior and does not imply that every interaction has passed a comparison.

Native entity settings matched explicit numeric values from the supplied behavior packs for 69/69 movement speeds, 67/67 maximum health values, 48/48 player look distances and 29/29 panic multipliers. Collision width and height each matched 80/81 raw entries. The hoglin has an adult override. These comparisons exclude absent properties and do not measure pathfinding or decisions over time.

## Reproduction

Run from perlite with the project's reference executable and data directory.

```sh
python3 tools/benchmark_bds.py --server-version 1.26.71.1 --reference-exe /path/to/bedrock_reference_columns --data ../resources/data --output results.json
```

This run used the native terrain backends and structure writers in a standalone test executable with a tabular export of the project block registry and a zlib adapter. It did not exercise the full client, network, or ECS simulation.
