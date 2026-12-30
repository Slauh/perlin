#pragma once
#include "world/level/levelgen/LegacyOctave.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace perlin::server::nether {
    constexpr int kHeight = 128;
    constexpr int kSeaLevel = 32;

    // Terrain density of a chunk on a 4x8x4 cell grid; positive is rock.
    class Density {
    public:
        explicit Density(int64_t seed);
        // Columns x then z, each bottom up.
        void Fill(int chunkX, int chunkZ, std::span<float, 16 * 16 * kHeight> out) const;

    private:
        static constexpr int kGridWidth = 5, kGridHeight = 17;
        using Grid = std::array<float, kGridWidth * kGridWidth * kGridHeight>;
        Grid Corners(int chunkX, int chunkZ) const;
        std::vector<LegacyOctave> minimum, maximum, blend;
    };

    enum class Biome : uint8_t { Wastes, SoulSandValley, CrimsonForest, WarpedForest, BasaltDeltas };

    // The biome of each block column of a chunk, the same at every height.
    class BiomeGrid {
    public:
        Biome At(int x, int z) const {
            return columns[static_cast<size_t>((x & 15) * 16 + (z & 15))];
        }
        std::array<Biome, 256> columns{};
    };

    class Climate {
    public:
        explicit Climate(int64_t seed);
        Biome AtBlock(int x, int z) const;
        BiomeGrid Biomes(int chunkX, int chunkZ) const;

    private:
        struct Corner {
            float x, z;
            Biome biome;
        };
        Biome Pick(int x, int z) const;
        Corner Point(int qx, int qz) const;
        static Biome Nearest(int x, int z, const Corner* first, int stride);
        uint64_t zoomSeed;
        std::array<std::vector<LegacyOctave>, 2> fields;
    };

    // The generator's index of a Nether biome.
    int TableIndex(Biome biome);
}
