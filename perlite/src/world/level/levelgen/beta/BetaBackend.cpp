#include "BetaBackend.hpp"
#include "world/level/block/BlockCatalog.hpp"
#include "world/level/levelgen/GeneratorBiomes.hpp"
#include <numbers>

namespace perlin::server::beta {
    BetaBackend::BetaBackend(int64_t seed) : population(seed) {
        const auto block = [](const char* name) {
            return BlockCatalog::Instance().DefaultBlock(name);
        };
        auto& registry = BlockRegistry::Instance();
        palette[1] = block("stone");
        palette[2] = block("grass_block");
        palette[3] = block("dirt");
        palette[7] = block("bedrock");
        palette[8] = block("flowing_water");
        palette[9] = block("water");
        palette[10] = block("flowing_lava");
        palette[11] = block("lava");
        palette[12] = block("sand");
        palette[13] = block("gravel");
        palette[24] = block("sandstone");
        palette[79] = block("ice");
        palette[4] = block("cobblestone");
        palette[14] = block("gold_ore");
        palette[15] = block("iron_ore");
        palette[16] = block("coal_ore");
        palette[17] = block("oak_log");
        palette[18] = registry.Intern("minecraft:oak_leaves", {{"persistent_bit", false}, {"update_bit", false}});
        palette[21] = block("lapis_ore");
        palette[31] = block("short_grass");
        palette[32] = block("deadbush");
        palette[37] = block("dandelion");
        palette[38] = block("poppy");
        palette[39] = block("brown_mushroom");
        palette[40] = block("red_mushroom");
        palette[49] = block("obsidian");
        palette[48] = block("mossy_cobblestone");
        palette[52] = block("mob_spawner");
        palette[54] = block("chest");
        palette[56] = block("diamond_ore");
        palette[73] = block("redstone_ore");
        palette[78] = block("snow_layer");
        palette[81] = block("cactus");
        palette[82] = block("clay");
        palette[83] = block("reeds");
        palette[86] = block("pumpkin");
        palette[100] = block("spruce_log");
        palette[101] = registry.Intern("minecraft:spruce_leaves", {{"persistent_bit", false}, {"update_bit", false}});
        palette[102] = block("birch_log");
        palette[103] = registry.Intern("minecraft:birch_leaves", {{"persistent_bit", false}, {"update_bit", false}});
        palette[104] = block("fern");
        constexpr const char* names[] = {"minecraft:flowing_water", "minecraft:water",
                                         "minecraft:flowing_lava", "minecraft:lava"};
        for (int i = 0; i < 4; ++i)
            for (int depth = 0; depth < 16; ++depth) {
                const auto id = registry.Intern(names[i], {{"liquid_depth", int32_t(depth)}});
                liquids[i][depth] = id;
            }
    }

    void BetaBackend::Build(ChunkPos pos, ChunkColumn& out) const {
        const auto source = population.Base(pos.x, pos.z);
        const auto& blocks = source->blocks;
        const auto& climate = source->climate;
        std::array<uint8_t, kCells> biomes;
        for (int x = 0; x < 16; ++x)
            for (int z = 0; z < 16; ++z) {
                const auto id = climate.biome[x * 16 + z];
                out.SetBiome(x, z, GeneratorBiomeOf(id), id);
                biomes[CellIndex(x, 0, z)] = id;
            }
        for (int y = 1; y < 16; ++y)
            std::copy_n(biomes.begin(), 256, biomes.begin() + 256 * y);
        std::array<uint16_t, kCells> cells;
        for (int section = 0; section < 8; ++section) {
            for (int x = 0; x < 16; ++x)
                for (int z = 0; z < 16; ++z)
                    for (int y = 0; y < 16; ++y)
                        cells[CellIndex(x, y, z)] = palette[blocks[Index(x, section * 16 + y, z)]];
            const int slot = section - kMinY / 16;
            out.SetSection(slot, cells.data());
            out.SetBlockBiomes(slot, biomes.data());
        }
    }

    void BetaBackend::Generate(std::span<const ChunkPos> positions, std::span<ChunkColumn> out) {
        for (size_t i = 0; i < std::min(positions.size(), out.size()); ++i)
            Build(positions[i], out[i]);
    }

    bool BetaBackend::LocateBiome(int biome, int fromX, int fromZ, int radius,
                                  const std::atomic<bool>& cancel, int& x, int& y, int& z) {
        if (biome < 0 || biome >= static_cast<int>(kGeneratorBiomes.size()))
            return false;
        const auto id = kGeneratorBiomes[biome].id;
        const auto check = [&](int px, int pz) {
            if (population.Terrain().ClimateAtPoint(px, pz).biome != id)
                return false;
            ChunkColumn chunk;
            Build({px >> 4, pz >> 4}, chunk);
            x = px;
            z = pz;
            y = 127;
            while (y > 63 && !chunk.Get(px & 15, y, pz & 15))
                --y;
            return true;
        };
        constexpr int step = 16;
        for (int r = 0; r <= radius && !cancel.load(); r += step) {
            for (int i = -r; i <= r; i += step)
                if (check(fromX + i, fromZ - r) || (r && check(fromX + i, fromZ + r)))
                    return true;
            for (int i = step - r; i < r; i += step)
                if (check(fromX - r, fromZ + i) || check(fromX + r, fromZ + i))
                    return true;
        }
        return false;
    }

    bool BetaBackend::FindSpawn(int& x, int& y, int& z) {
        if (population.Spawn(x, z)) {
            y = 64;
            return true;
        }
        for (int radius = 0; radius <= 5; ++radius)
            for (int dx = -radius; dx <= radius; ++dx)
                for (int dz = -radius; dz <= radius; ++dz) {
                    if (std::max(std::abs(dx), std::abs(dz)) != radius)
                        continue;
                    ChunkColumn chunk;
                    Build({dx, dz}, chunk);
                    for (int i = 0; i < 256; ++i) {
                        int h = 127;
                        while (h >= 63 && !chunk.Get(i / 16, h, i % 16))
                            --h;
                        if (h < 63 || h > 125)
                            continue;
                        const auto floor = chunk.Get(i / 16, h, i % 16);
                        if (floor != palette[2] && floor != palette[12])
                            continue;
                        x = dx * 16 + i / 16;
                        y = h + 1;
                        z = dz * 16 + i % 16;
                        return true;
                    }
                }
        return false;
    }

    void BetaBackend::Decorate(ChunkPos pos, const ChunkColumn* const[], ChunkColumn& out) const {
        const auto write = [&](const Change& change) {
            const auto id = change.depth ? liquids[change.block - 8][change.depth] : palette[change.block];
            out.Set(change.x, change.y, change.z, id);
            if (change.block == 8 || change.block == 10)
                out.generated.push_back({GeneratedExtra::Spring, pos.x * 16 + change.x, change.y,
                                         pos.z * 16 + change.z, {}});
        };
        const auto rooms = [&](int dx, int dz, const std::vector<Dungeon>& dungeons) {
            const int x = (pos.x + dx) * 16, z = (pos.z + dz) * 16;
            const auto owns = [&](int u, int v) {
                return u / 16 == -dx && v / 16 == -dz;
            };
            for (const auto& room : dungeons) {
                if (owns(room.x, room.z))
                    out.generated.push_back({GeneratedExtra::DungeonSpawner, x + room.x, room.y,
                                             z + room.z, room.mob});
                for (const auto& chest : room.chests) {
                    if (!owns(chest.x, chest.z))
                        continue;
                    for (uint8_t slot = 0; slot < chest.slots.size(); ++slot) {
                        const auto item = chest.slots[slot];
                        if (item.count)
                            out.generated.push_back({GeneratedExtra::ChestSlot, x + chest.x, room.y,
                                                     z + chest.z, item.Name(), slot, uint8_t(item.count)});
                    }
                }
            }
        };
        population.ComposePending(pos.x, pos.z, write, rooms, [&](const Change& c) {
            out.generated.push_back({GeneratedExtra::FallingBlock, pos.x * 16 + c.x, c.y,
                                     pos.z * 16 + c.z, {}});
        });
    }
}
