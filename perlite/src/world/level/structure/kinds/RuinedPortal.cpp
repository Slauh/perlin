#include "world/level/levelgen/bedrock/BlockTraits.hpp"
#include <algorithm>
#include <cstdlib>
#include <map>
#include "world/level/structure/kinds/Kinds.hpp"

namespace perlin::server::structure {
    void BuildRuinedPortal(Start& start) {
        if (start.world.bedrockProfile) {
            auto random = start.PopulationRandom();
            const int ox = start.chunkX * 16, oz = start.chunkZ * 16;
            const bool buried = random.NextFloat() < .5f;
            const int turn = random.NextInt(4);
            const bool mirror = random.NextFloat() >= .5f;
            const bool giant = random.NextFloat() < .05f;
            const auto path = std::string("ruined_portal/") + (giant ? "giant_portal_" : "portal_") +
                              std::to_string(1 + random.NextInt(giant ? 3 : 10));
            const auto& world = start.world;
            const bool nether = world.dimension == kNether;
            const bool ocean = !nether && start.CenterIn({"ocean","deep_ocean","cold_ocean","deep_cold_ocean",
                "lukewarm_ocean","deep_lukewarm_ocean","warm_ocean","frozen_ocean","deep_frozen_ocean",
                "swamp","mangrove_swamp"});
            const bool desert = !nether && start.CenterIn({"desert"});
            if (auto model = ReadPiece(world, path, buried || nether)) {
                const auto [ex, ez] = Turned(turn, model->sizeX, mirror ? -model->sizeZ : model->sizeZ);
                // Round each inclusive box midpoint toward the larger coordinate.
                const int cx = ox + (ex + (ex > 0)) / 2;
                const int cz = oz + (ez + (ez > 0)) / 2;
                std::map<std::pair<int,int>, std::shared_ptr<const ChunkColumn>> columns;
                const auto solid = [&](int x, int y, int z) {
                    if (!world.terrain)
                        return y < world.ground(x,z);
                    auto& col = columns[{x >> 4,z >> 4}];
                    if (!col)
                        col = world.terrain(x >> 4, z >> 4);
                    if (!col)
                        return false;
                    const auto id = col->Get(x & 15, y, z & 15);
                    if (id == BlockRegistry::kAir)
                        return false;
                    const auto& entry = bedrock::Blocks::Get().Entry(id);
                    return entry.liquid ? !ocean && entry.fluid == bedrock::Fluid::Water : entry.solid;
                };
                const auto height = [&](int x, int z) {
                    if (!world.terrain)
                        return world.ground(x,z);
                    int y = world.maxY;
                    while (y > world.minY && !solid(x,y,z))
                        --y;
                    return y + 1;
                };
                const int low = world.minY + 15;
                int y = nether ? low + random.NextInt(85) : height(cx,cz) - 1;
                if (!nether && buried) {
                    const int bottom = start.CenterIn({"windswept_hills","jagged_peaks","frozen_peaks",
                        "stony_peaks","windswept_forest"}) ? 70 : low;
                    y -= model->sizeY + 1;
                    if (y > bottom)
                        y = bottom + random.NextInt(y - bottom + 1);
                } else if (desert) {
                    y += 1 - model->sizeY + random.NextInt(6);
                }
                while (y > low) {
                    int corners = 0;
                    for (int x : {ox, ox + ex})
                        for (int z : {oz, oz + ez})
                            corners += solid(x, y - 1, z);
                    if (corners >= 3)
                        break;
                    --y;
                }
                if (y < world.minY || y + model->sizeY - 1 > world.maxY)
                    return;
                if (!nether && world.terrain) {
                    constexpr float chance[] = {1,1,1,1,1,1,1,.9f,.9f,.8f,.7f,.6f,.4f,.2f};
                    const int offset = random.NextInt(std::max(1, 8 - (model->sizeX + model->sizeZ + 2) / 4));
                    Blueprint base("portal_ground", 29, 16, 29);
                    for (int dx = -14; dx <= 14; ++dx)
                        for (int dz = -14; dz <= 14; ++dz) {
                            const int d = offset + std::abs(dx) + std::abs(dz);
                            if (d >= 14 || random.NextDouble() >= chance[d])
                                continue;
                            const int surface = height(cx+dx,cz+dz) - 1;
                            const int top = buried || desert ? std::min(y,surface) : surface;
                            if (std::abs(top - y) > 3)
                                continue;
                            for (int depth = 0; depth <= 9 && (depth < 2 || random.NextFloat() < .5f); ++depth)
                                base.Set(dx + 14, top - y + 12 - depth, dz + 14,
                                         random.NextFloat() < .05f ? "magma" : "netherrack");
                        }
                    start.Add(std::move(base), 0, cx - 14, y - 12, cz - 14);
                }
                start.Add(std::move(model), turn, ox, y, oz, mirror);
                return;
            }
        }
        Blueprint b("ruined_portal", 9, 8, 7);
        b.Fill(0, 0, 0, 8, 0, 6, "netherrack");
        b.Fill(2, 1, 3, 2, 5, 3, "obsidian");
        b.Fill(6, 1, 3, 6, 4, 3, "obsidian");
        b.Fill(2, 1, 3, 6, 1, 3, "obsidian");
        b.Set(6, 3, 3, "crying_obsidian");
        b.Set(4, 1, 4, "gold_block");
        b.Chest(7, 1, 4, "north", "chests/ruined_portal");
        const int x = start.CenterX(), z = start.CenterZ();
        start.Add(std::move(b), 0, x - 4, start.world.ground(x, z) - 1, z - 3);
    }
}
