#pragma once
#include <algorithm>
#include <cstdint>
#include <span>

namespace perlin::gpu {
    // Shares binding 9 with the mutually exclusive DX12 work graph.
    struct TerrainTile {
        float minX, minY, minZ;
        uint32_t live;
        float maxX, maxY, maxZ;
        uint32_t bounded;
        uint32_t reserved[4];
    };
    static_assert(sizeof(TerrainTile) == 48);

    template <class Record> TerrainTile BuildTerrainTile(std::span<const Record> records) {
        TerrainTile tile{};
        for (size_t i = 0; i < records.size() && i < 32; ++i) {
            const auto& r = records[i];
            if (r.bucket == ~0u)
                continue;
            if (!tile.live) {
                tile.minX = r.minX;
                tile.minY = r.minY;
                tile.minZ = r.minZ;
                tile.maxX = r.maxX;
                tile.maxY = r.maxY;
                tile.maxZ = r.maxZ;
            } else {
                tile.minX = std::min(tile.minX, r.minX);
                tile.minY = std::min(tile.minY, r.minY);
                tile.minZ = std::min(tile.minZ, r.minZ);
                tile.maxX = std::max(tile.maxX, r.maxX);
                tile.maxY = std::max(tile.maxY, r.maxY);
                tile.maxZ = std::max(tile.maxZ, r.maxZ);
            }
            tile.live |= 1u << i;
        }
        // Fragmented allocations may span the world. Use only occupancy there.
        tile.bounded = tile.maxX - tile.minX <= 256 && tile.maxZ - tile.minZ <= 256;
        return tile;
    }
}
