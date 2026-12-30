#pragma once
#include "world/level/levelgen/nether/NetherView.hpp"
#include "world/level/levelgen/bedrock/BlockTraits.hpp"

namespace perlin::server::nether {
    inline uint16_t VineAge(bool twisting, int age) {
        static const auto states = [] {
            const auto& blocks = bedrock::Blocks::Get();
            std::array<std::array<uint16_t, 25>, 2> values{};
            for (int i = 0; i < 2; ++i) {
                const std::string name = i ? "twisting_vines" : "weeping_vines";
                const auto id = blocks.Id(name);
                for (int n = 0; n < 25; ++n)
                    values[i][n] = bedrock::Blocks::Runtime(blocks.With(id, name + "_age", int32_t(n)));
            }
            return values;
        }();
        return states[twisting][age];
    }
    inline int VineLength(bedrock::MersenneTwister& random) {
        int length = 1 + random.NextInt(7);
        if (random.NextInt(6) == 0)
            length *= 2;
        return random.NextInt(5) == 0 ? 1 : length;
    }
    inline void VineColumn(SourceView& v, int x, int y, int z, int length, int minAge, bool twisting,
                           bedrock::MersenneTwister& random) {
        const int step = twisting ? 1 : -1;
        for (int n = 0; n <= length && v.Air(x, y, z); ++n, y += step)
            v.Set(x, y, z, VineAge(twisting, minAge + random.NextInt(25 - minAge)));
    }
    inline void TwistingCluster(SourceView& v, int x, int y, int z, bedrock::MersenneTwister& random) {
        const auto offset = [&] {
            const int first = random.NextInt(10);
            return first - random.NextInt(10) - 5;
        };
        for (int n = 0; n < 100; ++n) {
            const int u = x + offset(), w = z + offset(), h = y + random.NextInt(5) - 4;
            if (!v.Air(u, h, w))
                continue;
            const auto soil = v.Get(u, h - 1, w);
            if (soil == v.blocks.netherrack || soil == v.blocks.warpedNylium || soil == v.blocks.warpedWart)
                VineColumn(v, u, h, w, VineLength(random), 0, true, random);
        }
    }
    inline void WeepingCluster(SourceView& v, int x, int y, int z, bedrock::MersenneTwister& random) {
        const auto support = [&](int u, int h, int w) {
            const auto b = v.Get(u, h, w);
            return b == v.blocks.netherrack || b == v.blocks.wartBlock;
        };
        if (!v.Air(x, y, z) || !support(x, y + 1, z))
            return;
        v.Set(x, y, z, v.blocks.wartBlock);
        for (int n = 0; n < 200; ++n) {
            const int u = x + random.NextInt(12) - 6, h = y + random.NextInt(7) - 5,
                      w = z + random.NextInt(12) - 6;
            if (!v.Air(u, h, w))
                continue;
            const int adjacent = support(u - 1, h, w) + support(u + 1, h, w) + support(u, h - 1, w) +
                                 support(u, h + 1, w) + support(u, h, w - 1) + support(u, h, w + 1);
            if (adjacent == 1)
                v.Set(u, h, w, v.blocks.wartBlock);
        }
        for (int n = 0; n < 100; ++n) {
            const int u = x + random.NextInt(16) - 8, h = y + random.NextInt(9) - 8,
                      w = z + random.NextInt(16) - 8;
            if (v.Air(u, h, w) && support(u, h + 1, w))
                VineColumn(v, u, h, w, VineLength(random), 17, false, random);
        }
    }
}
