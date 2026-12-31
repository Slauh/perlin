#include "world/level/levelgen/bedrock/BlockTraits.hpp"
#include <algorithm>
#include "world/level/structure/kinds/Kinds.hpp"

namespace perlin::server::structure {
    void BuildBuriedTreasure(Start& start) {
        if (start.world.bedrockProfile) {
            const int x = start.CenterX(), z = start.CenterZ();
            const int surface = start.world.ground(x - 8, z - 8) - 1;
            for (int dx : {-3, 1})
                for (int dz : {-3, 1})
                    for (int dy : {-3, 1})
                        if (!start.world.BiomeIn(x + dx, std::clamp(surface + dy, start.world.minY,
                                                                    start.world.maxY), z + dz,
                                                 {"beach", "snowy_beach", "stony_shore"}))
                            return;
            auto rng = start.PopulationRandom();
            const int depth = 4 + rng.NextInt(2);
            int y = start.world.ground(x, z) - depth;
            if (start.world.terrain) {
                const auto chunk = start.world.terrain(start.chunkX, start.chunkZ);
                if (!chunk)
                    return;
                const auto solid = [&](int u, int h, int v) {
                    if (h < start.world.minY || h > start.world.maxY)
                        return false;
                    const auto& entry = bedrock::Blocks::Get().Entry(chunk->Get(u, h, v));
                    return entry.bdsSolid && !entry.liquid;
                };
                y = start.world.maxY;
                while (y > 6 && !solid(8, y, 8))
                    --y;
                y = std::max(6, y + 1 - depth);
                while (y > 6 && !(solid(8, y + 1, 8) && solid(7, y, 8) && solid(9, y, 8) &&
                                  solid(8, y, 7) && solid(8, y, 9)))
                    --y;
                while (y > 6 && !solid(8, y - 1, 8))
                    --y;
            }
            Blueprint chest("buried_treasure", 1, 1, 1);
            chest.Chest(0, 0, 0, "north", "chests/buriedtreasure");
            start.Add(std::move(chest), 0, x, y, z);
            return;
        }
        const int x = start.chunkX * 16 + 9, z = start.chunkZ * 16 + 9;
        const int ground = start.world.ground(x, z);
        if (!start.world.BiomeIn(x, ground, z, {"beach", "snowy_beach"})) {
            return;
        }
        Blueprint b("buried_treasure", 3, 3, 3);
        b.Fill(0, 0, 0, 2, 2, 2, "sand");
        b.Chest(1, 1, 1, "north", "chests/buried_treasure");
        start.Add(std::move(b), 0, x - 1, ground - 4, z - 1);
    }
}
