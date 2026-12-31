#include "world/level/structure/kinds/Kinds.hpp"

namespace perlin::server::structure {
    void BuildIgloo(Start& start) {
        if (!start.CenterIn({"snowy_taiga", "snowy_plains", "snowy_slopes"})) {
            return;
        }
        if (start.world.bedrockProfile) {
            auto random = start.PopulationRandom();
            const int x = start.chunkX * 16, z = start.chunkZ * 16;
            const int y = start.world.ground(x, z) - 1;
            const int turn = random.NextInt(4);
            const int depth = random.NextDouble() < 0.5 ? 0 : 4 + random.NextInt(8);
            const bool cellar = depth && y - 3 * depth - 6 >= start.world.minY;
            auto top = ReadPiece(start.world, cellar ? "igloo/igloo_top_trapdoor" : "igloo/igloo_top_no_trapdoor");
            auto shaft = cellar ? ReadPiece(start.world, "igloo/igloo_middle") : nullptr;
            auto bottom = cellar ? ReadPiece(start.world, "igloo/igloo_bottom") : nullptr;
            if (top && (!cellar || (shaft && bottom))) {
                auto add = [&](const auto& part, int u, int v, int w) {
                    const auto [dx, dz] = Turned(turn, u, w);
                    start.Add(part, turn, x + dx, y + v, z + dz);
                };
                add(top, 0, 0, 0);
                if (cellar) {
                    for (int i = 1; i <= depth; ++i)
                        add(shaft, 2, -3 * i, 4);
                    add(bottom, 0, -3 * depth - 6, -2);
                }
                return;
            }
        }
        Blueprint b("igloo", 7, 5, 7);
        b.Hollow(0, 0, 0, 6, 3, 6, "snow");
        b.Fill(1, 4, 1, 5, 4, 5, "snow");
        b.Fill(3, 1, 0, 3, 2, 0, "air");
        b.Set(1, 1, 1, "crafting_table");
        b.Set(5, 1, 1, "furnace[minecraft:cardinal_direction=south]");
        const int x = start.CenterX(), z = start.CenterZ();
        start.Add(std::move(b), 0, x - 3, start.world.ground(x, z) - 1, z - 3);
    }
}
