#pragma once
#include "BetaRegion.hpp"
#include "world/level/levelgen/Generator.hpp"
#include <mutex>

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
            return 0;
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
        BetaRegion population;
        std::array<std::array<uint16_t, 16>, 4> liquids{};
        std::array<uint16_t, 105> palette{};
    };
}
