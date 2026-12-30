#pragma once
#include "world/level/levelgen/bedrock/Biomes.hpp"
#include "world/level/levelgen/bedrock/Terrain.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <optional>
#include <vector>

namespace perlin::server::bedrock {
    using BiomeHit = std::array<int, 3>;

    // Locate orders both 16-sample regions and positions within a region by
    // Chebyshev distance. Equal distances use increasing X, then Y, then Z.
    template<class Surface>
    std::optional<BiomeHit> LocateClimate(const BedrockTerrain& terrain, int id, int x, int z, int radius,
                                         const std::atomic<bool>& cancel, Surface surface) {
        const auto& tree = BiomeTree::Overworld();
        const auto def = terrain.Definition();
        const int bottom = def.minY + 5;
        if (radius < 0 || cancel.load())
            return {};
        const int reach = std::min(radius, 6400);
        const auto search = [&](int cx, int cz, int extent, int step, int top) -> std::optional<BiomeHit> {
            if (top < bottom || cancel.load())
                return {};
            const int width = 1 + extent * 2 / step;
            const int height = 1 + (top - bottom) / step;
            const int mid = (top - bottom + 1) / (2 * step);
            const BiomeHit origin{extent / step, mid, extent / step};
            struct Cell {
                int ring;
                BiomeHit pos;
            };
            const auto sort = [](auto& cells) {
                std::ranges::sort(cells, [](const Cell& a, const Cell& b) { return a.ring == b.ring ? a.pos < b.pos : a.ring < b.ring; });
            };
            std::vector<Cell> regions, cells;
            for (int i = 0; i < width; i += 16)
                for (int j = 0; j < height; j += 16)
                    for (int k = 0; k < width; k += 16) {
                        const int ring = std::max({std::abs(i / 16 - origin[0] / 16),
                                                   std::abs(j / 16 - mid / 16), std::abs(k / 16 - origin[2] / 16)});
                        regions.push_back({ring, {i, j, k}});
                    }
            sort(regions);
            cells.reserve(4096);
            for (const auto& region : regions) {
                if (cancel.load())
                    return {};
                const auto [a, b, c] = region.pos;
                const int nx = std::min(16, width - a), ny = std::min(16, height - b), nz = std::min(16, width - c);
                const int u = std::clamp(origin[0] - a, 0, nx), v = std::clamp(mid - b, 0, ny);
                const int w = std::clamp(origin[2] - c, 0, nz);
                cells.clear();
                for (int i = 0; i < nx; ++i)
                    for (int j = 0; j < ny; ++j)
                        for (int k = 0; k < nz; ++k) {
                            const int ring = std::max({std::abs(i - u), std::abs(j - v), std::abs(k - w)});
                            if (ring < std::max({nx, ny, nz}))
                                cells.push_back({ring, {i, j, k}});
                        }
                sort(cells);
                std::array<std::optional<ClimateColumn>, 256> columns{};
                for (const auto& cell : cells) {
                    if (cancel.load(std::memory_order_relaxed))
                        return {};
                    const auto [i, j, k] = cell.pos;
                    const int px = cx - extent + (a + i) * step, pz = cz - extent + (c + k) * step;
                    if (std::abs(px - x) > reach || std::abs(pz - z) > reach)
                        continue;
                    const int y = bottom + (b + j) * step;
                    auto& column = columns[i * 16 + k];
                    if (!column)
                        column = terrain.Column(px, pz);
                    if (tree.BiomeId(tree.Find(column->Point(y), nullptr)) == id)
                        return BiomeHit{px, y, pz};
                }
            }
            return {};
        };
        const int here = surface(x, z);
        if (ClimateBiomeAt(terrain, x, here, z) == id)
            return BiomeHit{x, here, z};
        for (int offset : {0, 32}) {
            if (offset > reach || cancel.load())
                break;
            const auto coarse = search(x + offset, z + offset, reach, 64, def.Top() - 1);
            if (!coarse || cancel.load())
                continue;
            const int px = (*coarse)[0], pz = (*coarse)[2];
            const int y = surface(px, pz);
            if (ClimateBiomeAt(terrain, px, y, pz) == id)
                return BiomeHit{px, y, pz};
            if (auto hit = search(px, pz, std::min(reach, 64), 16, y))
                return hit;
        }
        return {};
    }
}
