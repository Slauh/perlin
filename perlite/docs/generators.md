# Generator profiles

Create a singleplayer world from **Create New World → World → Generator**. Choose Bedrock, Java or Beta 1.7.3. Turn on **Superflat** alongside the generator to use custom layers with that edition’s mechanics. **Customize Superflat Layers** then replaces the structures control. Beta layers start at Y 0 and stop at 127. Java and Bedrock layers start at Y −64.

For a dedicated server, choose a fresh world folder and set the profile in `server.properties` before starting Perlite.

```properties
level-name=beta-test
level-seed=42
perlite-generator=beta-1.7.3
perlite-superflat=false
```

| ID | Overworld | Gameplay |
|---|---|---|
| `bedrock` | Existing Perlite Bedrock generator | Existing Perlite rules |
| `java` | Shared modern density and biome code with Java-specific floor placement, cave random streams and decoration seeds | Tool damage and attack recharge based on server ticks |
| `beta-1.7.3` | 128 blocks high, legacy climate, density, surface, caves, veins, trees and snow | Instant food healing and bow shots, legacy tool damage, no hunger drain, no hunger-based healing, no sprint or falling critical hits, placement below Y 128 |

## Existing worlds

Perlite stores the profile in the `PerliteGenerator` tag of `level.dat`. When a world reopens, this tag takes precedence over the setting for new worlds. The independent `Generator` tag stores 2 for Superflat. Legacy `perlite-generator=flat` continues to select Bedrock Superflat. Worlds with an absent tag or the old `vanilla` name keep the previous Bedrock fallback. Unknown saved profiles stop loading so exploration cannot silently mix generators. Back up worlds before testing. Changing the property does not convert existing saves.

## Multiplayer and visuals

Perlite uses its existing Bedrock connection for every profile. A Beta world advertises `perlite:beta-1.7.3` in the StartGame scenario identifier. Perlin applies the local sprint restriction and hides the hunger bar. A server with its own compatible Beta rules can send the same identifier. For a server without that identifier, select **Multiplayer → Add Server** or **Edit**, choose Bedrock and set **Mechanics** to **Beta 1.7.3**. The override follows the saved address. It only changes client behavior. The remote server still decides food, combat and placement rules.
For an original Beta server, select **Beta 1.7.3 (14)** in the multiplayer protocol picker, or use `beta://host:25565`. Perlin connects directly over TCP. The adapter handles the offline-mode handshake, world and block data, movement, health, chat, common entity packets and basic inventory interactions. It uses the existing Java 1.8.9 session internally. The client keeps its verified Java account requirement for remote connections. Localhost works with an offline account. Servers requiring the retired online authentication service cannot be joined. Beta lacks a modern server list ping, so availability stays unknown. Entity metadata, some world effects and inventory interactions are incomplete. Unsupported packet types end the session to avoid misreading the unframed stream.

In **Perlin → Network**, **Join Beta Perlite worlds** controls multiplayer access. **Use Beta visuals on beta servers** is on by default and covers singleplayer too. On entry a notification confirms automatic activation or recommends Beta visuals if disabled. Leaving restores your normal styles. Both switches default to on.

Choose **Rendering Style** and **Lighting Style** under Quality, and **Animation Style** under Animations. Beta uses a temperature-dependent sky palette, eased sun angle, sunrise tint, weather-dependent skylight, clouds at Y 108, a full moon and monochrome lighting. The animation option uses the existing classic hand transforms, an eight-tick default swing and jump tilt. It hides the offhand and suppresses later sword blocking, eating and bow draw poses. Underwater fog approximates the old effect using the current renderer's linear fog. The sky uses the available eye biome temperature and falls back to 0.5. The renderer now samples the legacy 16-bit trigonometric phase and applies Beta cloud tints. A standalone comparison across 24,000 ticks matched all seven sampled clear-sky values per tick (angle, daylight, stars and sunrise RGBA). This tests the CPU calculations before GPU shading. The graphical result still needs in-game inspection. To mix styles in a Beta world, disable automatic Beta visuals.

## Implementation and verification

The shared profile table lives in `src/world/level/GeneratorProfile.hpp`. Terrain creation goes through `perlite/src/world/level/levelgen/Backends.cpp`. Beta generation runs in C++ without the reference JAR.

Each Beta population origin can change four columns. BetaRegion caches 18 × 18 raw columns with their climates and four tiles of 8 × 8 population origins. Each tile includes one additional row and column of dependencies. Origins replay previous writes into a private overlay before generating features. Each origin has one owner, so the order in which workers request destinations does not affect which pass publishes each change. The dependency boundary approximates the original server's loading order. A full tile can require substantial extra work on a cold request, especially when moving between distant regions.

### R5 simulation changes

The production backend and the saved-world comparison use the same column composition code. Finalization works on compact block IDs and skips redundant writes. The backend no longer needs a 64 KiB reverse palette. The loaded chunk and lighting systems still sit outside the standalone comparison.

* Vegetation changes include the light threshold for mushrooms, reeds on dirt and grass, leaf replacement of small plants, and grass on lit lake shores. Leaves look for logs within four steps.
* Springs spread in waves, account for drops into liquid and harden adjacent lava. Flowing blocks can settle into still blocks while retaining depth. Beta samples 80 positions per Overworld column at the default random tick speed. The sampler starts from the world seed and shares its stream across loaded columns. It does not replicate the server's full update history.
* The shared block scheduler groups updates by deadline and retains insertion order within a deadline. Overdue updates with different deadlines now run earliest first across all profiles. Beta limits scheduled flow to 1,000 updates per tick.
* Beta handles armor wear, durability-weighted protection and the damage remainder across hits. A 1,024-set comparison against the server JAR matched the armor value hash. The Beta branch skips modern combat enchantment bonuses, shields and totem saves. Mining without a harvest-capable tool uses the legacy hardness penalty.
* Spiders acquire targets in darkness and can leap at close range. Daylight ignition and distant despawn attempts now use probabilistic checks. Light sensing still uses an approximation based on time and surface height. Actor, combat and fluid translation units passed syntax checks. No full Perlite simulation was run.

The generator tests include six single-column fixtures, 100 seed-42 terrain hashes and ten isolated population fixtures. The raw byte comparison against the supplied Beta client JAR matched all 3,276,800 block IDs after surface generation and cave carving. The JAR harness handles vertical light loss through leaves and stops after the first spring outlet. Seeds 0 through 9 at chunk (0,0) matched the supplied client JAR harness across 32 × 32 × 128 block IDs per seed. This harness simplifies lighting and fluid updates and ignores metadata. A separate comparison of 1,024 dungeon chests with seed 42 matched the slot contents hash and the next random value.

### Comparing a populated world

The comparison covers chunks −5 through 4 on each axis. Only the 128-high legacy block IDs are compared. The test excludes metadata, lighting, inventories and entities. It compares native generation with a saved world after a live connection. Perlite's own server ticks do not run during this test.

| Seed 42 comparison | Exact chunks | Different block IDs |
|---|---:|---:|
| Raw generation against client JAR | 100/100 | 0 |
| R5 controlled ordered decoration against client JAR | 100/100 | 0 |
| R3 against original populated server save | 2/100 | 10,948 |
| R4 against original populated server save | 27/100 | 4,166 |
| R4 against second populated server save | 31/100 | 2,205 |
| R5 against original populated server save | 32/100 | 4,073 |
| R5 against second populated server save | 35/100 | 2,135 |
| Original server save against second server save | 33/100 | 4,131 |

Both server runs used fresh worlds, the same properties and an eight-second headless connection. The player spawned at different locations. The two saves differed in lava state, foliage, gravel and other blocks. Reproducing a particular live save requires more information than the terrain seed.

### Controlled population test

The Java adapter substitutes a small world for the client generator. It prepares an 18 × 18 area, decorates 17 × 17 origins in x-major order and extracts the central 10 × 10 columns. The C++ test uses the same order and the native decorator. Both use simplified lighting, stop spring simulation at the initial outlet and omit live updates. This intentionally excludes production tile boundaries, later fluid propagation, final settlement and server ticks. The comparison matched all 3,276,800 block IDs. Separately, all 100 isolated seed-42 origins matched in the 32 × 32 × 128 single-pass comparison.

Run with the supplied Beta client JAR and a JDK from the repository root. Use a new output directory. The JAR is required only to regenerate reference data. Without an argument, the test checks per-column hashes.

```sh
mkdir beta-reference
javac -cp "$BETA_CLIENT_JAR" -d beta-reference perlite/tests/reference/beta/fd.java
java -cp "beta-reference:$BETA_CLIENT_JAR" fd beta-reference/columns.bin
c++ -std=c++23 -O2 -ffp-contract=off -Iperlite/src -Isrc perlite/tests/beta_population_test.cpp perlite/src/world/level/levelgen/beta/Beta{Terrain,Noise,Caves}.cpp -o beta-population
./beta-population beta-reference/columns.bin
```

### Performance and live-save comparison

Five fresh processes per version using GCC, C++23, -O2 and -ffp-contract=off took 480, 515, 417, 415 and 460 ms for R4 and 388, 411, 398, 349 and 414 ms for R5. The medians were 460 and 398 ms. The standalone test includes generation and file reads. Timings can vary with machine load. A separate synthetic queue test adding and draining 120,000 fluid updates took 22.4 ms median for R4 and 23.5 ms for R5 over five runs. The new scheduler avoids scanning all future events but adds bucket management costs. These tests do not measure FPS or complete server tick latency.

Run from the repository root in Bash with a trusted, stopped Beta server save containing the populated area. Choose a fresh output file. The comparison returns 1 for differences.

```sh
python3 perlite/tests/beta_region_check.py /path/to/world reference.bin
c++ -std=c++23 -O2 -ffp-contract=off -Iperlite/src -Isrc perlite/tests/beta_region_check.cpp perlite/src/world/level/levelgen/beta/Beta{Terrain,Noise,Caves}.cpp -o beta-region
./beta-region reference.bin
```

The optional `--raw` argument after the file path compares against an unpopulated reference stream in the same x, z, y byte order. The generator profile test includes the reference hashes so it can run without a JAR. The worker test compares serial and concurrent placements on negative coordinates and after tile eviction.

```sh
for test in generator_profiles_test beta_region_workers; do
    c++ -std=c++23 -O2 -ffp-contract=off -pthread -Iperlite/src -Iperlite/include -Isrc "perlite/tests/$test.cpp" perlite/src/world/level/levelgen/beta/Beta{Terrain,Noise,Caves}.cpp -o "$test"
    "./$test"
done
c++ -std=c++23 -Isrc -I/path/to/glm tests/renderer/BetaLightingTest.cpp src/client/systems/gfx/Lightmap.cpp -o beta-light
./beta-light
```

Full parity remains open for overlapping features, fluid timing, light, spawn selection, mob AI and combat. Crafting, inventory, redstone, dimensions and parts of movement still use shared Perlite code. Modern Java generation shares the Bedrock terrain router.

### Live connection test

`tests/java/beta_server_smoke.cpp` takes a local TCP port and connects as PerlinTest. Run it against a disposable Beta 1.7.3 server bound to 127.0.0.1 with online-mode=false, level-seed=42 and view-distance=3. Keep offline mode confined to loopback. The server listed PerlinTest during an eight-second run. Perlin received 49 chunks and eight mobs, landed at Y 96 and exchanged movement and time updates. This headless test used the real JavaConnection with system zlib and a JSONUI stand-in for unrelated parsing. It did not exercise the graphical client, remote authentication or Perlite's own simulation. Full CMake configuration was blocked by dependency downloads.

The standalone protocol test checks fragmented packets, Unicode, movement, full chunk conversion, lighting and malformed bounds. Run it from the repository root on a system with zlib.

```sh
c++ -std=c++23 -Isrc -DPERLIN_JAVA_TEST_ZLIB tests/java/beta_protocol_selftest.cpp src/network/java/JavaTarget.cpp -lz -o beta-test
./beta-test
```

For an in-game check, create a normal and Superflat world for each edition. Reopen each world, cross a chunk boundary and verify that the terrain and rules persist. On a dedicated server, change the properties after the first save and verify the original edition and layers persist. Join a Beta world, toggle automatic visuals, then join a Bedrock world and verify the hunger bar and saved styles return.
