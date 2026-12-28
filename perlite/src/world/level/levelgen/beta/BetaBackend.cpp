#include "BetaBackend.hpp"
#include "world/level/block/BlockCatalog.hpp"
#include "world/level/levelgen/GeneratorBiomes.hpp"
#include <numbers>

namespace perlin::server::beta {
    BetaBackend::BetaBackend(int64_t seed) : seed(seed), terrain(seed) {
        const auto block = [](const char* name) {
            return BlockCatalog::Instance().DefaultBlock(name);
        };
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
        palette[18] = block("oak_leaves");
        palette[21] = block("lapis_ore");
        palette[31] = block("short_grass");
        palette[32] = block("deadbush");
        palette[37] = block("dandelion");
        palette[38] = block("poppy");
        palette[39] = block("brown_mushroom");
        palette[40] = block("red_mushroom");
        palette[48] = block("mossy_cobblestone");
        palette[52] = block("mob_spawner");
        palette[56] = block("diamond_ore");
        palette[73] = block("redstone_ore");
        palette[78] = block("snow_layer");
        palette[81] = block("cactus");
        palette[82] = block("clay");
        palette[83] = block("reeds");
        palette[86] = block("pumpkin");
        palette[100] = block("spruce_log");
        palette[101] = block("spruce_leaves");
        palette[102] = block("birch_log");
        palette[103] = block("birch_leaves");
        palette[104] = block("fern");
        for (size_t i = 1; i < palette.size(); ++i)
            if (palette[i])
                legacy[palette[i]] = static_cast<uint8_t>(i);
        Random world(seed);
        saltX = world.NextLong() / 2 * 2 + 1;
        saltZ = world.NextLong() / 2 * 2 + 1;
    }

    void BetaBackend::Build(ChunkPos pos, ChunkColumn& out) const {
        Blocks blocks;
        const auto climate = terrain.Weather(pos.x * 16, pos.z * 16);
        terrain.Generate(pos.x, pos.z, climate, blocks);
        terrain.Surface(pos.x, pos.z, climate, blocks);
        Carve(seed, pos.x, pos.z, blocks);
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
            if (terrain.ClimateAtPoint(px, pz).biome != id)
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

    std::shared_ptr<const Population> BetaBackend::Populate(
        ChunkPos pos, int dx, int dz, const ChunkColumn* const region[]) const {
        const int cx = pos.x + dx, cz = pos.z + dz;
        auto& entry = cache[(uint32_t(cx) & 15) + 16 * (uint32_t(cz) & 15)];
        std::lock_guard guard(entry.lock);
        if (entry.data && entry.x == cx && entry.z == cz)
            return entry.data;
        const auto sample = [&](int x, int y, int z) {
            const auto& column = *region[DecorationSlot(dx + (x >> 4), dz + (z >> 4))];
            return legacy[column.Get(x & 15, y, z & 15)];
        };
        const auto mixed = bedrock::WrapAdd(bedrock::WrapMul(cx, saltX), bedrock::WrapMul(cz, saltZ));
        Decorator pass(sample, mixed ^ seed, cx * 16, cz * 16);
        const auto biome = terrain.ClimateAtPoint(cx * 16 + 16, cz * 16 + 16).Vegetation();
        entry.data = std::make_shared<Population>(pass.Run(biome, terrain.TreeNoise(cx * 16, cz * 16)));
        entry.x = cx;
        entry.z = cz;
        return entry.data;
    }

    void BetaBackend::Decorate(ChunkPos pos, const ChunkColumn* const region[], ChunkColumn& out) const {
        for (int dz = -1; dz <= 0; ++dz)
            for (int dx = -1; dx <= 0; ++dx) {
                const auto population = Populate(pos, dx, dz, region);
                for (const auto& change : (*population)[-dx - 2 * dz])
                    out.Set(change.x, change.y, change.z, palette[change.block]);
            }
        const auto weather = terrain.Weather(pos.x * 16, pos.z * 16);
        for (int x = 0; x < 16; ++x)
            for (int z = 0; z < 16; ++z) {
                const double temperature = weather.temperature[x * 16 + z];
                if (temperature >= 0.8)
                    continue;
                int y = 128;
                while (y > 0 && !out.Get(x, y - 1, z))
                    --y;
                if (y == 0 || y == 128 || temperature - (y - 64) / 64.0 * 0.3 >= 0.5)
                    continue;
                const auto floor = legacy[out.Get(x, y - 1, z)];
                if ((floor < 8 || floor > 11) && floor != 79 && floor != 31 && floor != 32 &&
                    (floor < 37 || floor > 40) && floor != 83 && floor != 104)
                    out.Set(x, y, z, palette[78]);
            }
    }
}
