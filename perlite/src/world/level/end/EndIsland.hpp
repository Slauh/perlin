#pragma once
#include "world/level/levelgen/bedrock/Random.hpp"

namespace perlin::server::theend {
    constexpr uint32_t gatewayIslandSeed(int x, int y, int z) {
        constexpr uint64_t salt = 0x9e3779b9u;
        uint64_t hash = 0;
        for (int coordinate : {x, y, z})
            hash ^= uint64_t(coordinate) + salt + (hash << 6) + (hash >> 2);
        return static_cast<uint32_t>(hash);
    }

    template<class Set>
    void islandLayers(bedrock::MersenneTwister& rng, int x, int y, int z, Set set) {
        // Half-block radius units keep the inclusive edge exact on all platforms.
        int diameter = 8 + 2 * rng.NextInt(3);
        while (diameter > 1) {
            const int bound = (diameter + 1) / 2;
            const int limit = (diameter + 2) * (diameter + 2);
            for (int dx = -bound; dx <= bound; ++dx)
                for (int dz = -bound; dz <= bound; ++dz)
                    if (4 * (dx * dx + dz * dz) <= limit)
                        set(x + dx, y, z + dz);
            --y;
            diameter -= 1 + 2 * rng.NextInt(2);
        }
    }

    template<class Set>
    void scatterIsland(bedrock::MersenneTwister& rng, float height, int minX, int minZ, Set set) {
        if (height >= -20.f || rng.NextInt(14) != 0)
            return;
        const int x = minX + 8 + rng.NextInt(16);
        const int y = 55 + rng.NextInt(16);
        const int z = minZ + 8 + rng.NextInt(16);
        islandLayers(rng, x, y, z, set);
        if (rng.NextInt(4) == 0)
            islandLayers(rng, x, y, z, set);
    }
}
