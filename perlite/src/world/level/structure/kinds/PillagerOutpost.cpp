#include "world/level/levelgen/bedrock/BlockTraits.hpp"
#include <algorithm>
#include <array>
#include "world/level/structure/kinds/Kinds.hpp"

namespace perlin::server::structure {
    void BuildPillagerOutpost(Start& start) {
        const auto& world = start.world;
        const int ox = start.chunkX * 16, oz = start.chunkZ * 16;
        const int biomeY = world.bedrockProfile ? world.ground(ox, oz) - 1 : world.ground(ox + 8, oz + 8) - 1;
        if (!world.BiomeIn(ox + 8, biomeY, oz + 8,
                           {"desert", "plains", "savanna", "snowy_plains", "taiga", "meadow", "frozen_peaks",
                            "jagged_peaks", "stony_peaks", "snowy_slopes", "grove", "cherry_grove",
                            "sunflower_plains", "snowy_taiga"}))
            return;
        if (world.bedrockProfile) {
            const auto region = [](int c) {
                return c / 80 - (c % 80 < 0);
            };
            bedrock::MersenneTwister rng(bedrock::RegionSeed(
                static_cast<uint32_t>(world.seed), region(start.chunkX), region(start.chunkZ), 165745296));
            rng.Skip(4);
            const int turn = rng.NextInt(4);
            const auto place = [&](const std::string& path, int x, int z, int rotation, bool feature) {
                auto model = ReadPiece(world, "pillageroutpost/" + path, true);
                if (!model)
                    return;
                const auto [dx, dz] = Turned(rotation, model->sizeX - 1, model->sizeZ - 1);
                const int hx = (std::abs(dx) + 1) / 2, hz = (std::abs(dz) + 1) / 2;
                const int cx = x + std::min(dx, 0) + hx, cz = z + std::min(dz, 0) + hz;
                const std::pair<int, int> samples[] = {
                    {cx, cz}, {cx + hx, cz}, {cx, cz + hz}, {cx - hx, cz}, {cx, cz - hz}};
                int lo = world.maxY, hi = world.minY, center = 0;
                for (auto [u, v] : samples) {
                    int h = world.ground(u, v);
                    if (world.terrain) {
                        const auto column = world.terrain(u >> 4, v >> 4);
                        if (!column)
                            return;
                        if (feature && bedrock::Blocks::Get().Entry(column->Get(u & 15, 62, v & 15)).liquid)
                            return;
                        h = world.maxY + 1;
                        while (h > world.minY && column->Get(u & 15, h - 1, v & 15) == BlockRegistry::kAir)
                            --h;
                    }
                    if (u == cx && v == cz)
                        center = h;
                    lo = std::min(lo, h);
                    hi = std::max(hi, h);
                }
                lo = std::max(63, lo);
                if (feature && hi - lo > 8)
                    return;
                const int y = feature ? center : hi - lo > 8 ? hi - 4 : (lo + hi) / 2;
                start.Add(std::move(model), rotation, x, y, z);
            };
            place("watchtower", ox, oz, turn, false);
            if (!start.pieces.empty()) {
                if (auto vines = ReadPiece(world, "pillageroutpost/watchtower_overgrown", false)) {
                    const int bottom = start.pieces.front().y;
                    start.Add(std::move(vines), turn, ox, bottom, oz);
                }
                const auto [dx, dz] = Turned(turn, 15, 15);
                const int mx = ox + std::min(dx, 0) + 8, mz = oz + std::min(dz, 0) + 8;
                std::array<std::pair<int, int>, 4> sites;
                for (int i = 0; i < 4; ++i) {
                    sites[i].first = mx + ((i & 1) ? -20 : 12) + rng.NextInt(8);
                    sites[i].second = mz + ((i & 2) ? -20 : 12) + rng.NextInt(8);
                }
                constexpr const char* features[] = {
                    "feature_cage1", "feature_cage2",   "feature_cage_with_allays",
                    "feature_logs",  "feature_targets", "feature_tent1",
                    "feature_tent2"};
                for (auto [u, v] : sites) {
                    if (rng.NextFloat() >= 0.9f)
                        continue;
                    const int rotation = rng.NextInt(4);
                    place(features[rng.NextInt(7)], u, v, rotation, true);
                }
                return;
            }
        }
        Blueprint b("watchtower", 9, 19, 9);
        b.Hollow(1, 0, 1, 7, 17, 7, "dark_oak_planks");
        for (int y = 4; y < 17; y += 4) {
            b.Fill(1, y, 1, 7, y, 7, "dark_oak_planks");
            b.Set(3, y, 3, "air");
        }
        for (int y = 1; y < 17; ++y) {
            b.Set(3, y, 3, "ladder[facing_direction=2]");
        }
        b.Fill(4, 1, 1, 4, 2, 1, "air");
        b.Fill(0, 18, 0, 8, 18, 8, "dark_oak_planks");
        b.Chest(5, 17, 5, "south", "chests/pillager_outpost");
        b.Mob(4, 17, 4, "minecraft:pillager");
        const int x = start.CenterX(), z = start.CenterZ();
        start.Add(std::move(b), 0, x - 4, start.world.ground(x, z) - 1, z - 4);
    }
}
