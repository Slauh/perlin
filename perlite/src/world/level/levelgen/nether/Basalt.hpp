#pragma once
#include "world/level/levelgen/bedrock/Random.hpp"

namespace perlin::server::nether {
    inline constexpr int kOffsets[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};

    template <class Region>
    void HangingPillar(Region& region, int x, int y, int z, bedrock::MersenneTwister& random) {
        const auto& ids = region.blocks;
        const auto ceiling = region.Get(x, y + 1, z);
        if (!region.Air(x, y, z) ||
            (ceiling != ids.soulSand && ceiling != ids.soulSoil && ceiling != ids.netherrack))
            return;
        float chances[4];
        for (float& chance : chances)
            chance = 0.87f + random.NextFloat() * 0.07999998f;
        random.Skip(1);
        while (y > 0 && region.Air(x, y, z)) {
            region.Set(x, y, z, ids.basalt);
            for (int i = 0; i < 4; ++i) {
                const int u = x + kOffsets[i][0], v = z + kOffsets[i][1];
                if (random.NextFloat() < chances[i] && region.Air(u, y, v) && !region.Air(u, y + 1, v))
                    region.Set(u, y, v, ids.basalt);
            }
            --y;
            random.Skip(1);
        }
        for (const auto& [dx, dz] : kOffsets)
            if (!region.Air(x + dx, y, z + dz))
                region.Set(x + dx, y + 1, z + dz, ids.basalt);
        for (int dx = -3; dx <= 3; ++dx)
            for (int dz = -3; dz <= 3; ++dz) {
                if (random.NextInt(10) < std::abs(dx * dz))
                    continue;
                for (int h = y; h > y - 3 && h > 0; --h)
                    if (!region.Air(x + dx, h - 1, z + dz)) {
                        region.Set(x + dx, h, z + dz, ids.basalt);
                        break;
                    }
            }
    }

    template <class Region>
    void LavaDelta(Region& region, int x, int y, int z, bedrock::MersenneTwister& random) {
        const auto& ids = region.blocks;
        const int step = region.Solid(x, y, z) ? 1 : -1;
        for (;; y += step) {
            if (y < 2 || y >= 128)
                return;
            const auto below = region.Get(x, y - 1, z);
            if (region.Air(x, y, z) && !region.Air(x, y - 1, z) && below != ids.bedrock && below != ids.lava)
                break;
        }
        const auto enclosed = [&](int u, int v) {
            if (region.Get(u, y, v) == ids.lava || !region.Air(u, y + 1, v) || region.Air(u, y - 1, v))
                return false;
            for (const auto& [dx, dz] : kOffsets)
                if (region.Air(u + dx, y, v + dz))
                    return false;
            return true;
        };
        const bool shift = random.NextFloat() < 0.9f;
        const int ax = shift ? random.NextInt(3) : 0, az = shift ? random.NextInt(3) : 0;
        const int a = 3 + random.NextInt(4), b = 3 + random.NextInt(4);
        for (int u = x - a; u <= x + a; ++u)
            for (int v = z - b; v <= z + b; ++v) {
                if (std::abs(u - x) + std::abs(v - z) > std::max(a, b) || !enclosed(u, v))
                    continue;
                if (ax && az)
                    region.Set(u, y, v, ids.magma);
                if (enclosed(u + ax, v + az))
                    region.Set(u + ax, y, v + az, ids.lava);
            }
    }

    template <class Region>
    void BasaltColumns(Region& region, int x, int y, int z, bedrock::MersenneTwister& random) {
        const auto& ids = region.blocks;
        const auto floor = [&](int u, int h, int v) {
            return !region.Solid(u, h, v) && region.Solid(u, h - 1, v);
        };
        while (y > 0 && !floor(x, y, z))
            --y;
        if (!y)
            return;
        const bool tall = random.NextFloat() >= 0.3f;
        const int reach = tall ? 2 : 1, height = tall ? 5 + random.NextInt(6) : 1 + random.NextInt(4);
        const bool dense = random.NextFloat() < 0.9f;
        const int spread = dense ? 5 : 8;
        const auto cluster = [&](int cx, int cz, int radius, int budget) {
            for (int u = cx - radius; u <= cx + radius; ++u)
                for (int v = cz - radius; v <= cz + radius; ++v) {
                    const int distance = std::abs(u - cx) + std::abs(v - cz);
                    const int step = region.Solid(u, y, v) ? 1 : -1;
                    for (int n = 0, h = y; n < distance && h > 0 && h < 128; ++n, h += step) {
                        if (!floor(u, h, v))
                            continue;
                        const auto base = region.Get(u, h - 1, v);
                        if (base != ids.basalt && base != ids.blackstone)
                            break;
                        const int end = std::min(126, h + budget - distance / 2);
                        for (; h <= end && region.Get(u, h, v) != ids.bedrock; ++h)
                            region.Set(u, h, v, ids.basalt);
                        return;
                    }
                }
        };
        for (int trial = 0; trial < (dense ? 50 : 15); ++trial) {
            const int dx = random.NextInt(2 * spread + 1) - spread,
                      dz = random.NextInt(2 * spread + 1) - spread;
            const int left = height - std::abs(dx) - std::abs(dz);
            if (left > 0)
                cluster(x + dx, z + dz, reach + random.NextInt(reach), left);
        }
    }
}
