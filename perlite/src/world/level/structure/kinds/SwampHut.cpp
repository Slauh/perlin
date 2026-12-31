#include "world/level/structure/kinds/Kinds.hpp"

namespace perlin::server::structure {
    void BuildSwampHut(Start& start) {
        const int x = start.chunkX * 16, z = start.chunkZ * 16;
        if (start.world.bedrockProfile) {
            if (!start.CenterIn({"swamp"}))
                return;
            Blueprint hut("swamp_hut", 7, 7, 9);
            hut.Fill(0, 2, 0, 6, 3, 8, "air");
            hut.Fill(1, 1, 1, 5, 1, 7, "spruce_planks");
            hut.Fill(2, 1, 0, 4, 1, 0, "spruce_planks");
            hut.Fill(2, 2, 2, 3, 4, 2, "spruce_planks");
            hut.Set(4, 4, 2, "spruce_planks");
            hut.Fill(2, 2, 7, 4, 4, 7, "spruce_planks");
            for (int side : {1, 5}) {
                hut.Fill(side, 2, 3, side, 4, 6, "spruce_planks");
                hut.Set(side, 3, 4, "air");
                hut.Set(side, 2, 1, "oak_fence");
                for (int post : {2, 7}) {
                    hut.Fill(side, 0, post, side, 4, post, "oak_log");
                    hut.Support(side, post);
                }
            }
            hut.Set(5, 3, 5, "air");
            hut.Set(1, 3, 5, "flower_pot[update_bit=true]");
            hut.Set(2, 3, 2, "oak_fence");
            hut.Set(3, 3, 7, "oak_fence");
            hut.Set(3, 2, 6, "crafting_table");
            const int fill = 2 + 2 * start.PopulationRandom().NextInt(3);
            hut.Set(4, 2, 6, "cauldron[fill_level=" + std::to_string(fill) + "]");
            hut.Fill(1, 5, 2, 5, 5, 7, "spruce_planks");
            hut.Fill(0, 5, 1, 6, 5, 1, "spruce_stairs[weirdo_direction=3]");
            hut.Fill(0, 5, 8, 6, 5, 8, "spruce_stairs[weirdo_direction=2]");
            hut.Fill(0, 5, 2, 0, 5, 7, "spruce_stairs[weirdo_direction=0]");
            hut.Fill(6, 5, 2, 6, 5, 7, "spruce_stairs[weirdo_direction=1]");
            hut.Mob(2, 2, 5, "minecraft:witch");
            hut.Mob(2, 2, 5, "minecraft:cat");
            start.Add(std::move(hut), 0, x, ScatteredHeight(start, 7, 9) + 1, z);
            return;
        }
        const int ground = start.world.surface(x + 3, z + 4);
        if (!start.world.BiomeIn(x + 3, ground, z + 4, {"swamp"})) {
            return;
        }
        Blueprint b("swamp_hut", 7, 12, 9);
        const int f = 5; // the floor
        for (const int px : {1, 5}) {
            for (const int pz : {2, 7}) {
                b.Fill(px, 0, pz, px, f + 3, pz, "oak_log");
            }
        }
        b.Fill(1, f, 1, 5, f, 7, "spruce_planks");
        b.Fill(1, f + 1, 2, 5, f + 3, 7, "spruce_planks");
        b.Fill(2, f + 1, 3, 4, f + 3, 6, "air");
        b.Fill(3, f + 1, 2, 3, f + 2, 2, "air");
        b.Set(1, f + 2, 4, "air");
        b.Set(5, f + 2, 4, "air");
        b.Fill(1, f + 1, 1, 5, f + 1, 1, "oak_fence");
        b.Fill(0, f + 4, 1, 6, f + 4, 8, "spruce_planks");
        b.Fill(0, f + 4, 0, 6, f + 4, 0, "spruce_stairs[weirdo_direction=2]");
        b.Fill(0, f + 4, 8, 6, f + 4, 8, "spruce_stairs[weirdo_direction=3]");
        b.Set(4, f + 1, 6, "cauldron");
        b.Set(2, f + 1, 6, "crafting_table");
        b.Set(2, f + 2, 3, "flower_pot");
        b.Mob(3, f + 1, 4, "minecraft:witch");
        b.Mob(3, f + 1, 5, "minecraft:cat");
        start.Add(std::move(b), start.random.NextInt(4), x, ground - f, z);
    }
}
