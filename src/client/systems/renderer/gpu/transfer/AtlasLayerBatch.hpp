#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#include "client/systems/gfx/AtlasGrid.hpp"
#include "client/systems/renderer/gpu/transfer/AtlasMipCache.hpp"

namespace perlin::gpu {
    // Collects consecutive tiles that share a texture layer: a full layer is one copy per mip.
    template <class Write> class AtlasLayerBatch {
    public:
        AtlasLayerBatch(int grid, int tilePx, Write write) : grid_(grid), tilePx_(tilePx), write_(write) {}

        void Add(int tile, const TileMips& mips) {
            const AtlasCell cell = AtlasCellOf(tile % kAtlasPageTiles, grid_);
            if (count_ && tile != first_ + count_)
                Flush();
            if (!count_)
                first_ = tile;
            layers_.resize(mips.size());
            if (grid_ == 1) {
                // The same mip of many layers in a row, so that a driver can take them all at once.
                for (size_t mip = 0; mip < mips.size(); ++mip) {
                    if (!count_)
                        layers_[mip].clear();
                    layers_[mip].insert(layers_[mip].end(), mips[mip].begin(), mips[mip].end());
                }
                if (++count_ == kLayersInARow || (tile + 1) % kAtlasPageTiles == 0)
                    Flush();
                return;
            }
            for (size_t mip = 0; mip < mips.size(); ++mip) {
                const size_t row = Extent(mip) * 4, pitch = row * grid_;
                layers_[mip].resize(pitch * Extent(mip) * grid_);
                uint8_t* out = layers_[mip].data() + cell.y * Extent(mip) * pitch + cell.x * row;
                for (size_t y = 0; y < Extent(mip); ++y)
                    std::memcpy(out + y * pitch, mips[mip].data() + y * row, row);
            }
            ++count_;
            if ((tile + 1) % (grid_ * grid_) == 0)
                Flush();
        }

        void Flush() {
            if (!count_)
                return;
            const int page = first_ / kAtlasPageTiles, index = first_ % kAtlasPageTiles;
            if (grid_ == 1) {
                for (size_t mip = 0; mip < layers_.size(); ++mip) {
                    const uint32_t size = Extent(mip);
                    for (int i = 0; i < count_; ++i)
                        write_(page, static_cast<uint32_t>(index + i), static_cast<uint32_t>(mip), 0u, 0u,
                               size, size,
                               layers_[mip].data() + size_t{size} * size * 4 * static_cast<size_t>(i), 0u);
                }
                count_ = 0;
                return;
            }
            const bool full = count_ == grid_ * grid_;
            for (size_t mip = 0; mip < layers_.size(); ++mip) {
                const uint32_t size = Extent(mip), side = size * static_cast<uint32_t>(grid_);
                for (int done = 0; done < count_;) {
                    const AtlasCell cell = AtlasCellOf(index + done, grid_);
                    const int run = full ? count_ : std::min(count_ - done, grid_ - static_cast<int>(cell.x));
                    const uint32_t x = cell.x * size, y = cell.y * size;
                    write_(page, cell.layer, static_cast<uint32_t>(mip), x, y,
                           full ? side : size * static_cast<uint32_t>(run), full ? side : size,
                           layers_[mip].data() + (size_t{y} * side + x) * 4, side * 4);
                    done += run;
                }
            }
            count_ = 0;
        }

    private:
        static constexpr int kLayersInARow = 256;

        uint32_t Extent(size_t mip) const {
            return static_cast<uint32_t>(std::max(1, tilePx_ >> mip));
        }

        int grid_, tilePx_;
        Write write_;
        int first_ = 0, count_ = 0;
        TileMips layers_;
    };
}
