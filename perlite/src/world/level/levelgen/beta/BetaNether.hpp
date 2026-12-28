#pragma once
#include "NetherFeatures.hpp"
#include "../Generator.hpp"
#include "../GeneratorBiomes.hpp"
#include "../Columns.hpp"
#include "world/level/block/BlockCatalog.hpp"

namespace perlin::server::beta {
    class BetaNether final : public TerrainBackend {
        int64_t seed;
        BetaTerrain terrain;
        std::array<uint16_t, 90> palette{};

    public:
        explicit BetaNether(int64_t worldSeed) : seed(worldSeed), terrain(seed) {
            const auto block = [](const char* name) {
                return BlockCatalog::Instance().DefaultBlock(name);
            };
            palette[0] = BlockRegistry::kAir;
            palette[7] = block("bedrock");
            palette[10] = block("flowing_lava");
            palette[11] = block("lava");
            palette[13] = block("gravel");
            palette[39] = block("brown_mushroom");
            palette[40] = block("red_mushroom");
            palette[51] = block("fire");
            palette[87] = block("netherrack");
            palette[88] = block("soul_sand");
            palette[89] = block("glowstone");
        }
        const char* Name() const override {
            return "beta-1.7.3/nether";
        }
        bool ThreadSafe() const override {
            return true;
        }
        bool HasBiomes() const override {
            return true;
        }
        bool Decorates() const override {
            return true;
        }
        int DecorationReach() const override {
            return 2;
        }
        void Generate(std::span<const ChunkPos> positions, std::span<ChunkColumn> out) override {
            std::vector<uint16_t> cells(32768);
            std::array<uint8_t, kCells> biomes;
            biomes.fill(8);
            for (size_t i = 0; i < std::min(positions.size(), out.size()); ++i) {
                const auto [x, z] = positions[i];
                Blocks blocks;
                terrain.Nether(x, z, blocks);
                Carve(seed, x, z, blocks, true);
                std::transform(blocks.begin(), blocks.end(), cells.begin(), [&](auto id) {
                    return palette[id];
                });
                StoreColumns(cells, 128, out[i]);
                for (int u = 0; u < 16; ++u)
                    for (int v = 0; v < 16; ++v)
                        out[i].SetBiome(u, v, GeneratorBiomeOf(8), 8);
                for (int section = 0; section < kSections; ++section)
                    out[i].SetBlockBiomes(section, biomes.data());
            }
        }
        void Decorate(ChunkPos pos, const ChunkColumn* const region[], ChunkColumn& out) const override {
            auto read = [&](int x, int y, int z) {
                const auto* column = region[DecorationSlot(x >> 4, z >> 4)];
                if (!column)
                    return 0;
                const auto id = column->Get(x & 15, y, z & 15);
                for (int candidate : {0, 87, 7, 88, 13, 89})
                    if (id == palette[candidate])
                        return candidate;
                return 11;
            };
            auto write = [&](int x, int y, int z, int id) {
                out.Set(x, y, z, palette[id]);
                if (id == 10)
                    out.generated.push_back({GeneratedExtra::Spring, pos.x * 16 + x, y, pos.z * 16 + z, {}});
            };
            DecorateNether(pos.x, pos.z, read, write);
        }
    };
}
