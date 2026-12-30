#include "world/level/structure/kinds/Kinds.hpp"

namespace perlin::server::structure {
    void BuildTrailRuins(Start& start) {
        if (!start.CenterIn({"taiga", "snowy_taiga", "old_growth_pine_taiga", "old_growth_spruce_taiga",
                             "old_growth_birch_forest", "jungle"})) {
            return;
        }
        if (start.world.bedrockProfile) {
            const int x = start.CenterX(), z = start.CenterZ(), ground = start.world.ground(x, z);
            const int turn = start.random.NextInt(4);
            const auto variant = std::to_string(1 + start.random.NextInt(5));
            const auto tower = ReadPiece(start.world, "trail_ruins/tower/tower_" + variant);
            const auto roof = ReadPiece(start.world, "trail_ruins/tower/tower_top_" + variant);
            if (tower && roof && ground - tower->sizeY >= start.world.minY &&
                ground + roof->sizeY <= start.world.maxY) {
                const auto add = [&](const auto& model, int y) {
                    const auto [dx, dz] = Turned(turn, model->sizeX / 2, model->sizeZ / 2);
                    start.Add(model, turn, x - dx, y, z - dz);
                };
                add(tower, ground - tower->sizeY);
                add(roof, ground);
                return;
            }
        }
        Blueprint b("trail_ruins", 9, 11, 9);
        b.Hollow(0, 0, 0, 8, 9, 8, "hardened_clay");
        b.Fill(2, 0, 2, 6, 1, 6, "gravel");
        for (int i = 0; i < 5; ++i) {
            const int z = 2 + start.random.NextInt(5), x = 2 + start.random.NextInt(5);
            b.Set(x, 1, z, "suspicious_gravel");
        }
        const int x = start.CenterX(), z = start.CenterZ();
        start.Add(std::move(b), 0, x - 4, start.world.ground(x, z) - 9, z - 4);
    }
}
