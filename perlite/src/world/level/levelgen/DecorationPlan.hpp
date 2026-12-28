#pragma once
#include "world/level/levelgen/Generator.hpp"

namespace perlin::server {
    // Keep the requested columns at the front. A typical batch has one centre, and
    // each neighbour can then be indexed directly without sorting or searching.
    struct DecorationPlan {
        using Indices = std::array<size_t, kDecorationArea>;
        std::vector<ChunkPos> wanted;
        std::vector<Indices> regions;
        int reach;

        DecorationPlan(std::span<const ChunkPos> batch, int radius)
            : regions(batch.size()), reach(std::clamp(radius, 0, kDecorationReach)) {
            const size_t side = static_cast<size_t>(reach * 2 + 1);
            wanted.reserve(batch.size() * side * side);
            wanted.insert(wanted.end(), batch.begin(), batch.end());
            for (size_t i = 0; i < batch.size(); ++i)
                for (int dz = -reach; dz <= reach; ++dz)
                    for (int dx = -reach; dx <= reach; ++dx) {
                        auto& index = regions[i][DecorationSlot(dx, dz)];
                        if (!dx && !dz) {
                            index = i;
                            continue;
                        }
                        const ChunkPos p{batch[i].x + dx, batch[i].z + dz};
                        index = wanted.size();
                        if (batch.size() > 1)
                            index = static_cast<size_t>(std::ranges::find(wanted, p) - wanted.begin());
                        if (index == wanted.size())
                            wanted.push_back(p);
                    }
        }
    };
}
