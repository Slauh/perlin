#include "world/level/structure/kinds/Kinds.hpp"
#include "world/level/levelgen/StructureFile.hpp"
#include "world/level/levelgen/nether/NetherFeatures.hpp"
#include "world/level/levelgen/bedrock/BlockTraits.hpp"

namespace perlin::server::structure {
    void BuildNetherFossil(Start& start) {
        const int ox = start.chunkX * 16, oz = start.chunkZ * 16;
        if (!start.world.terrain || !start.world.BiomeIn(ox + 15, 64, oz + 15, {"soul_sand_valley"}))
            return;
        const auto base = nether::DecorationRandom(start.world.seed, start.chunkX, start.chunkZ).Seed();
        const auto seed = bedrock::FeatureRuleSeed(
            base, bedrock::FeatureRuleHash("minecraft:soulsand_valley_fossil_surface_feature"));
        bedrock::MersenneTwister scatter(seed), shape(seed);
        if (scatter.NextInt(2))
            return;
        const int x = ox + scatter.NextInt(16), z = oz + scatter.NextInt(16);
        int floor = 32 + scatter.NextInt(93);
        const int turn = shape.NextInt(4);
        nbt::Value root;
        if (!LoadStructure(start.world.dataDir,
                           "nether_fossils/fossil_" + std::to_string(shape.NextInt(14) + 1) + ".nbt", root))
            return;
        const auto size = root.Find("size"), palette = root.Find("palette"), rows = root.Find("blocks");
        if (!size || size->list.size() != 3 || !palette || !rows)
            return;
        for (const auto& dim : size->list)
            if (dim.integer <= 0 || dim.integer > 16)
                return;
        const int width = int(size->list[0].integer), height = int(size->list[1].integer),
                  depth = int(size->list[2].integer);
        const auto [dx, dz] = Turned(turn, width - 1, depth - 1);
        const auto& blocks = bedrock::Blocks::Get();
        const auto soul = blocks.Id("soul_sand");
        std::array<std::shared_ptr<const ChunkColumn>, 4> columns;
        for (int i = 0; i < 4; ++i)
            columns[i] = start.world.terrain((x + (i & 1 ? dx : 0)) >> 4, (z + (i & 2 ? dz : 0)) >> 4);
        for (;;) {
            if (--floor <= 32 || floor + height + 1 >= 128)
                return;
            bool fits = true;
            for (int i = 0; i < 4; ++i) {
                const int u = (x + (i & 1 ? dx : 0)) & 15, v = (z + (i & 2 ? dz : 0)) & 15;
                const auto id = columns[i]->Get(u, floor, v);
                const auto& entry = blocks.Entry(id);
                if (entry.fluid == bedrock::Fluid::Lava)
                    return;
                fits &= (id == soul || entry.full || entry.faceSupport != bedrock::SupportFaces::None) &&
                        columns[i]->Get(u, floor + height - 1, v) == BlockRegistry::kAir;
            }
            if (fits)
                break;
        }
        Blueprint fossil("nether_fossil", width, height, depth);
        for (const auto& row : rows->list) {
            const auto pos = row.Find("pos");
            const auto index = size_t(row.Int("state", -1));
            if (!pos || pos->list.size() != 3 || index >= palette->list.size())
                continue;
            const auto& block = palette->list[index];
            if (block.String("Name") != "minecraft:bone_block")
                continue;
            const auto props = block.Find("Properties");
            auto axis = props ? props->String("axis", "y") : "y";
            if (turn & 1 && axis != "y")
                axis = axis == "x" ? "z" : "x";
            int bx = int(pos->list[0].integer), by = int(pos->list[1].integer),
                bz = int(pos->list[2].integer);
            if (bx >= 0 && bx < width && by >= 0 && by < height && bz >= 0 && bz < depth)
                fossil.Set(bx, by, bz, "bone_block[pillar_axis=" + axis + "]");
        }
        start.Add(std::move(fossil), turn, x, floor + 1, z);
        if (shape.NextFloat() > 0.5f)
            return;
        constexpr const char* directions[] = {"south", "west", "north", "east"};
        const auto direction = directions[shape.NextInt(4)];
        const int u = x + shape.NextInt(std::max(0, dx)), v = z + shape.NextInt(std::max(0, dz));
        const auto column = start.world.terrain(u >> 4, v >> 4);
        const auto [localX, localZ] = Turned((4 - turn) % 4, u - x, v - z);
        for (int h = 0; h < height; ++h) {
            if (start.pieces.back().blueprint->At(localX, h, localZ))
                return;
            if (column->Get(u & 15, floor + h + 1, v & 15) != BlockRegistry::kAir)
                continue;
            if (column->Get(u & 15, floor + h, v & 15) == blocks.Id("soul_soil")) {
                Blueprint ghast("dried_ghast", 1, 1, 1);
                ghast.Set(0, 0, 0,
                          std::string("dried_ghast[minecraft:cardinal_direction=") + direction + "]");
                start.Add(std::move(ghast), 0, u, floor + h + 1, v);
            }
            return;
        }
    }
}
