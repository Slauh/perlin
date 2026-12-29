#pragma once
#include "client/systems/gfx/AtlasGrid.hpp"
#include <array>
#include <algorithm>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <tuple>
#include <vector>

// Planning for GPU texture scatter: many small RGBA8 rectangles written by one
// compute dispatch per destination mip, instead of one copy per subresource
// (one D3D12 copy can write only one mip of one layer).
//
// The dispatch reads a raw buffer that holds, for each job, four words
// {layer, x | y << 16, width | height << 16, byte offset of its texels} and
// then the jobs' texels, row-major and tightly packed. Thread (x, y, job)
// stores one texel. The shader is atlas_scatter.slang; ApplyScatterBatch is
// its CPU reference.
namespace perlin::gpu {
    // Small animated tiles can use the live copy queue without a UAV dispatch
    // per mip. Keep packed uploads for larger tiles and concurrent compute.
    constexpr bool PreferAtlasCopies(bool d3d12, bool liveCopies, bool parallelCompute, int tilePixels) {
        return d3d12 && liveCopies && !parallelCompute && tilePixels > 0 && tilePixels <= 32;
    }

    struct ScatterWrite {
        uint32_t texture = 0, mip = 0, layer = 0, x = 0, y = 0, width = 0, height = 0;
        size_t byteOffset = 0;
    };

    struct ScatterBatch {
        uint32_t texture = 0, mip = 0;
        uint32_t first = 0, count = 0; // range of the plan order
        uint32_t maxWidth = 0, maxHeight = 0;
        uint64_t words = 0; // job table plus texels
    };

    constexpr uint32_t kScatterJobWords = 4;
    constexpr uint32_t kScatterGroupSize = 8;
    constexpr uint32_t kScatterMaxExtent = 0xFFFF;
    constexpr uint32_t kScatterMaxJobs = 65535;

    inline bool ScatterWritesOverlap(const ScatterWrite& a, const ScatterWrite& b) {
        return a.texture == b.texture && a.mip == b.mip && a.layer == b.layer && a.x < b.x + b.width &&
               b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
    }

    // A shared texel implies a shared cell in the same destination mip.
    // Hash collisions and removed writes can only trigger an exact check.
    class ScatterCoverage {
    public:
        bool MayOverlap(const ScatterWrite& w, bool empty) {
            if (empty) {
                occupied.reset();
                saturated = false;
            }
            if (saturated)
                return true;
            const uint32_t shift = 4 - std::min(w.mip, 4u);
            const uint32_t left = w.x >> shift, top = w.y >> shift;
            const uint32_t right = (w.x + w.width - 1) >> shift;
            const uint32_t bottom = (w.y + w.height - 1) >> shift;
            // Large regions are rare. Fall back to exact comparisons for
            // the rest of this batch instead of walking a large grid.
            if (right - left >= 8 || bottom - top >= 8) {
                saturated = true;
                return true;
            }
            const uint32_t key = w.texture * 2654435761U ^ w.layer * 2246822519U ^ w.mip * 3266489917U;
            bool possible = false;
            for (uint32_t y = top; y <= bottom; ++y)
                for (uint32_t x = left; x <= right; ++x) {
                    const uint32_t bin = (key + x + y * 2053U) & 32767U;
                    possible |= occupied[bin];
                    occupied.set(bin);
                }
            return possible;
        }

    private:
        std::bitset<32768> occupied;
        bool saturated = false;
    };

    // Animation ticks interleave the native pages and the Java atlas, one mip
    // chain per tile. Sort just the textures and scatter indices in input order.
    inline bool OrderAtlasWrites(std::span<const ScatterWrite> writes, std::span<uint32_t> order) {
        if (order.size() != writes.size())
            return false;
        struct Atlas {
            uint32_t texture;
            std::array<uint32_t, 16> offsets;
        };
        std::array<Atlas, kAtlasMaxPages + 1> atlases{};
        size_t used = 0;
        for (const auto& w : writes) {
            if (w.mip >= atlases.front().offsets.size())
                return false;
            size_t slot = 0;
            while (slot < used && atlases[slot].texture != w.texture)
                ++slot;
            if (slot == used) {
                if (used == atlases.size())
                    return false;
                atlases[used++].texture = w.texture;
            }
            ++atlases[slot].offsets[w.mip];
        }
        std::sort(atlases.begin(), atlases.begin() + used, [](const Atlas& a, const Atlas& b) {
            return a.texture < b.texture;
        });
        uint32_t offset = 0;
        for (size_t slot = 0; slot < used; ++slot)
            for (auto& bin : atlases[slot].offsets) {
                const auto count = bin;
                bin = offset;
                offset += count;
            }
        for (uint32_t i = 0; i < writes.size(); ++i) {
            const auto& w = writes[i];
            size_t slot = 0;
            while (atlases[slot].texture != w.texture)
                ++slot;
            order[atlases[slot].offsets[w.mip]++] = i;
        }
        return true;
    }

    // Groups writes by texture and mip. Within a group no two writes overlap (the
    // caller guarantees it), so the order of their stores does not matter.
    inline void PlanScatterBatches(std::span<const ScatterWrite> writes, std::vector<uint32_t>& order,
                                   std::vector<ScatterBatch>& batches, uint32_t maxJobs = kScatterMaxJobs) {
        order.resize(writes.size());
        if (writes.size() < 32 || !OrderAtlasWrites(writes, order)) {
            for (uint32_t i = 0; i < order.size(); ++i)
                order[i] = i;
            std::stable_sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
                return std::tie(writes[a].texture, writes[a].mip) <
                       std::tie(writes[b].texture, writes[b].mip);
            });
        }
        batches.clear();
        maxJobs = std::max<uint32_t>(1, maxJobs);
        for (uint32_t i = 0; i < order.size();) {
            const ScatterWrite& head = writes[order[i]];
            ScatterBatch batch;
            batch.texture = head.texture;
            batch.mip = head.mip;
            batch.first = i;
            while (i < order.size() && batch.count < maxJobs && writes[order[i]].texture == head.texture &&
                   writes[order[i]].mip == head.mip) {
                const ScatterWrite& w = writes[order[i]];
                batch.maxWidth = std::max(batch.maxWidth, w.width);
                batch.maxHeight = std::max(batch.maxHeight, w.height);
                batch.words += uint64_t{w.width} * w.height;
                ++batch.count;
                ++i;
            }
            batch.words += uint64_t{batch.count} * kScatterJobWords;
            batches.push_back(batch);
        }
    }

    inline void AppendScatterPixels(std::vector<uint8_t>& pixels, const uint8_t* src, uint32_t width,
                                    uint32_t height, uint32_t pitch) {
        const size_t rowBytes = size_t{width} * 4;
        if (pitch == rowBytes) {
            pixels.insert(pixels.end(), src, src + rowBytes * height);
            return;
        }
        const size_t start = pixels.size();
        pixels.resize(start + rowBytes * height);
        for (uint32_t row = 0; row < height; ++row)
            std::memcpy(pixels.data() + start + row * rowBytes, src + size_t{row} * pitch, rowBytes);
    }

    inline void PackScatterBatch(const ScatterBatch& batch, std::span<const uint32_t> order,
                                 std::span<const ScatterWrite> writes, std::span<const uint8_t> pixels,
                                 uint32_t* out) {
        uint32_t at = batch.count * kScatterJobWords;
        for (uint32_t j = 0; j < batch.count; ++j) {
            const ScatterWrite& w = writes[order[batch.first + j]];
            const uint32_t n = w.width * w.height;
            uint32_t* job = out + size_t{j} * kScatterJobWords;
            job[0] = w.layer;
            job[1] = w.x | (w.y << 16);
            job[2] = w.width | (w.height << 16);
            job[3] = at * 4u;
            std::memcpy(out + at, pixels.data() + w.byteOffset, size_t{n} * sizeof(uint32_t));
            at += n;
        }
    }

    // CPU reference of the compute shader, for tests: applies a packed batch to
    // one RGBA8 mip of an array texture stored as layers * width * height texels.
    inline void ApplyScatterBatch(std::span<const uint32_t> packed, uint32_t jobs, uint32_t mipWidth,
                                  uint32_t mipHeight, std::span<uint32_t> mip) {
        for (uint32_t j = 0; j < jobs; ++j) {
            const uint32_t* job = packed.data() + size_t{j} * kScatterJobWords;
            const uint32_t x0 = job[1] & 0xFFFFu, y0 = job[1] >> 16;
            const uint32_t w = job[2] & 0xFFFFu, h = job[2] >> 16;
            for (uint32_t y = 0; y < h; ++y)
                for (uint32_t x = 0; x < w; ++x)
                    mip[(size_t{job[0]} * mipHeight + y0 + y) * mipWidth + x0 + x] =
                        packed[job[3] / 4u + size_t{y} * w + x];
        }
    }
}
