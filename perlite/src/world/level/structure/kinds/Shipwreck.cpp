#include "world/level/levelgen/bedrock/BlockTraits.hpp"
#include <algorithm>
#include "world/level/structure/kinds/Kinds.hpp"

namespace perlin::server::structure {
    void BuildShipwreck(Start& start) {
        if (!start.CenterIn({"ocean", "deep_ocean", "cold_ocean", "deep_cold_ocean", "lukewarm_ocean",
                             "deep_lukewarm_ocean", "warm_ocean", "frozen_ocean", "deep_frozen_ocean",
                             "beach", "snowy_beach"})) {
            return;
        }
        if (start.world.bedrockProfile) {
            auto random = start.PopulationRandom();
            const int turn = random.NextInt(4);
            const bool beach = start.CenterIn({"beach", "snowy_beach"});
            int index = random.NextInt(20);
            if (beach)
                index = random.NextInt(14);
            constexpr const char* hulls[] = {"sideways", "rightsideup", "upsidedown"};
            constexpr const char* pieces[] = {"full", "fronthalf", "backhalf"};
            std::string path = "shipwreck/sw";
            if (index < 2) {
                path += "withmast";
            } else {
                path += hulls[(index - 2) / 6];
                path += pieces[(index - 2) % 3];
            }
            if (index == 1 || (index >= 2 && (index - 2) % 6 >= 3))
                path += "degraded";
            if (auto model = ReadPiece(start.world, path, beach)) {
                constexpr const char* woods[][2] = {{"oak","spruce"}, {"jungle","spruce"}, {"dark_oak","jungle"},
                    {"dark_oak","spruce"}, {"spruce","oak"}, {"spruce","jungle"}, {"spruce","dark_oak"},
                    {"oak","birch"}, {"spruce","acacia"}};
                const auto& choice = woods[random.NextInt(9)];
                model->ShipWood(choice[0], choice[1]);
                const int ox = start.chunkX * 16 + ((turn == 1 || turn == 2) ? 15 : 0);
                const int oz = start.chunkZ * 16 + (turn >= 2 ? 15 : 0);
                const int width = turn % 2 ? model->sizeZ : model->sizeX;
                const int length = turn % 2 ? model->sizeX : model->sizeZ;
                int sum = 0, count = 0;
                for (int i = width / 4; i <= width * 3 / 4; ++i)
                    for (int j = length / 4; j <= length * 3 / 4; ++j) {
                        const int px = ox + (turn == 1 || turn == 2 ? -i : i);
                        const int pz = oz + (turn >= 2 ? -j : j);
                        int floor = start.world.ground(px, pz) - 1;
                        if (start.world.terrain) {
                            const auto col = start.world.terrain(px >> 4, pz >> 4);
                            if (col) {
                                floor = start.world.maxY;
                                while (floor > start.world.minY) {
                                    const auto id = col->Get(px & 15, floor, pz & 15);
                                    if (id != BlockRegistry::kAir && !bedrock::Blocks::Get().Entry(id).liquid)
                                        break;
                                    --floor;
                                }
                            }
                        }
                        sum += floor + 1;
                        ++count;
                    }
                const int y = std::max(beach ? 63 : start.world.minY, sum / count - (index >= 14 ? 4 : 2));
                start.Add(std::move(model), turn, ox, y, oz);
                return;
            }
        }
        Blueprint b("shipwreck", 7, 8, 19);
        b.Hollow(1, 0, 1, 5, 4, 17, "oak_planks");
        b.Fill(2, 4, 5, 4, 4, 13, "air");
        b.Fill(3, 4, 8, 3, 7, 8, "oak_log");
        b.Chest(2, 1, 3, "south", "chests/shipwrecksupply");
        b.Chest(4, 1, 15, "north", "chests/shipwrecktreasure");
        const int x = start.CenterX(), z = start.CenterZ();
        start.Add(std::move(b), 0, x - 3, start.world.ground(x, z) - 2, z - 9);
    }
}
