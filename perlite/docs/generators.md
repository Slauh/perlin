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

Choose **Rendering Style** and **Lighting Style** under Quality, and **Animation Style** under Animations. Beta uses a shorter fog transition start distance, clouds at Y 108, a full moon, a monochrome light ramp, an eight-tick default swing, classic hand poses and jump tilt. To mix styles in a Beta world, disable automatic Beta visuals.

## Implementation and verification

The shared profile table lives in `src/world/level/GeneratorProfile.hpp`. Terrain creation goes through `perlite/src/world/level/levelgen/Backends.cpp`. Beta generation runs in C++ without the reference JAR.

Beta population runs over four columns per origin. A bounded cache holds 256 immutable sets of changes. Each destination replays its four overlapping origins in a fixed order, so neighboring workers can reuse the same placements. The cache is scoped to a single terrain backend and seed. Population includes lakes, dungeon rooms, clay and ore deposits, trees, flowers, grass, mushrooms, reeds, pumpkins, cacti and springs. Snow uses local temperature and elevation.

The generator tests include six raw terrain fixtures, an isolated ore fixture and eight single-origin population fixtures. The population comparison used seeds 0 through 9 at chunk (0,0) in the supplied JAR with a small world harness. It compared block IDs over 32 × 32 × 128 cells, ignoring metadata and using simplified lighting and fluid updates. Seeds 1 and 4 differed at one and two water cells respectively. The fixtures cover the other eight seeds. This does not establish complete world parity. Remaining differences include adjacent feature interactions, dungeon loot and spawner behavior, lighting, fluid ticks, spawn selection and tree variants. The modern Java profile shares the Bedrock terrain router. The Nether, End, mobs, crafting, redstone, inventory and parts of movement and combat still use shared Perlite code.

The standalone protocol test checks fragmented packets, Unicode, movement, full chunk conversion, lighting and malformed bounds. Run it from the repository root on a system with zlib.

```sh
c++ -std=c++23 -Isrc -DPERLIN_JAVA_TEST_ZLIB tests/java/beta_protocol_selftest.cpp src/network/java/JavaTarget.cpp -lz -o beta-test
./beta-test
```

For an in-game check, create a normal and Superflat world for each edition. Reopen each world, cross a chunk boundary and verify that the terrain and rules persist. On a dedicated server, change the properties after the first save and verify the original edition and layers persist. Join a Beta world, toggle automatic visuals, then join a Bedrock world and verify the hunger bar and saved styles return.
