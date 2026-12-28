#pragma once
#include "BetaPopulation.hpp"
#include <mutex>
#include "world/level/levelgen/Generator.hpp"

namespace perlin::server::beta {
    class BetaBackend final : public TerrainBackend {
    public:
        explicit BetaBackend(int64_t seed);
        const char* Name() const override {
            return "beta-1.7.3/overworld";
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
            return 1;
        }
        size_t PreferredBatch() const override {
            return 4;
        }
        bool LocateBiome(int biome, int fromX, int fromZ, int radius, const std::atomic<bool>& cancel, int& x,
                         int& y, int& z) override;
        bool FindSpawn(int& x, int& y, int& z) override;
        void Generate(std::span<const ChunkPos> positions, std::span<ChunkColumn> out) override;
        void Decorate(ChunkPos pos, const ChunkColumn* const region[], ChunkColumn& out) const override;

    private:
        void Build(ChunkPos pos, ChunkColumn& out) const;
        std::shared_ptr<const Population> Populate(ChunkPos pos, int dx, int dz,
                                                   const ChunkColumn* const region[]) const;

        struct Entry {
            std::mutex lock;
            int x = 0, z = 0;
            std::shared_ptr<const Population> data;
        };
        mutable std::array<Entry, 256> cache;
        int64_t seed, saltX, saltZ;
        BetaTerrain terrain;
        std::array<uint16_t, 105> palette{};
        std::array<uint8_t, 65536> legacy{};
    };
}
