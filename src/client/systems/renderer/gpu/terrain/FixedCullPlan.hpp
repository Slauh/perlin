#pragma once
#include <algorithm>
#include <conduit/upload_order.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <vector>

namespace perlin::gpu {
    // All layers occupy disjoint ranges in the same per-page vertex arena.
    // Sort the columns once instead of sorting the expanded section records.
    template <class Chunk> struct CullColumn {
        const Chunk* chunk;
        uint32_t page;
        bool lod;
        int64_t distance = 0;
    };

    // Draw order starts at this position. It follows the camera in steps, because
    // each new order rewrites the records.
    struct CullOrigin {
        static constexpr int kStep = 2;
        int x = 0, z = 0;

        bool Follow(int chunkX, int chunkZ) {
            if (std::abs(chunkX - x) < kStep && std::abs(chunkZ - z) < kStep)
                return false;
            x = chunkX;
            z = chunkZ;
            return true;
        }
        // Squared and in half blocks, between the middles of the column and the origin's chunk.
        int64_t Distance(int cx, int cz, int size) const {
            const int64_t dx = int64_t{2} * cx * size + size - (int64_t{32} * x + 16);
            const int64_t dz = int64_t{2} * cz * size + size - (int64_t{32} * z + 16);
            return dx * dx + dz * dz;
        }
    };

    // Columns are grouped by page. With an origin, near columns of a page come first, so
    // that the depth test rejects the terrain behind them.
    template <class Map, class Chunk, class Wanted>
    void OrderCullColumns(const Map& chunks, const Map& lods, std::vector<CullColumn<Chunk>>& order,
                          Wanted&& wanted, const CullOrigin* origin = nullptr) {
        order.clear();
        if (order.capacity() < chunks.size() + lods.size())
            order.reserve(std::max(chunks.size() + lods.size(), order.capacity() * 2));
        const auto collect = [&](const Map& source, bool lod) {
            for (const auto& entry : source) {
                const auto& g = entry.second;
                if (g.page >= 0 && wanted(static_cast<uint32_t>(g.page)))
                    order.push_back({&g, static_cast<uint32_t>(g.page), lod,
                                     origin ? origin->Distance(g.cx, g.cz, g.size) : 0});
            }
        };
        collect(chunks, false);
        collect(lods, true);
        if (origin) {
            std::sort(order.begin(), order.end(), [](const auto& a, const auto& b) {
                if (a.page != b.page)
                    return a.page < b.page;
                return a.distance != b.distance ? a.distance < b.distance : a.chunk->vOff < b.chunk->vOff;
            });
            return;
        }
        conduit::order_uploads(
            order,
            [](const auto& column) {
                return column.page;
            },
            [](const auto& column) {
                return column.chunk->vOff;
            });
    }
    template <class Map, class Chunk>
    void OrderCullColumns(const Map& chunks, const Map& lods, std::vector<CullColumn<Chunk>>& order) {
        OrderCullColumns(chunks, lods, order, [](uint32_t) {
            return true;
        });
    }

    // Compare small contiguous blocks. A compact edit needs at most eight
    // copies. Once the limit is reached coalesce subsequent changes.
    struct FixedCullWrites {
        struct Range {
            size_t first, end;
        };
        std::array<Range, 8> ranges{};
        size_t count = 0;
        template <class Record>
        void Plan(const std::vector<Record>& previous, const std::vector<Record>& next, bool full) {
            count = 0;
            if (next.empty())
                return;
            if (full || previous.empty()) {
                ranges[count++] = {0, next.size()};
                return;
            }
            constexpr size_t block = 64;
            for (size_t i = 0; i < next.size(); i += block) {
                const size_t end = std::min(i + block, next.size());
                if (end <= previous.size() &&
                    !std::memcmp(previous.data() + i, next.data() + i, (end - i) * sizeof(Record)))
                    continue;
                if (count && (ranges[count - 1].end == i || count == ranges.size()))
                    ranges[count - 1].end = end;
                else
                    ranges[count++] = {i, end};
            }
            // Trim only the outer edges of each merged copy. Interior gaps
            // stay coalesced so sparse edits never add command submissions.
            for (size_t i = 0; i < count; ++i) {
                auto& range = ranges[i];
                const auto unchanged = [&](size_t index) {
                    return index < previous.size() &&
                           !std::memcmp(&previous[index], &next[index], sizeof(Record));
                };
                while (range.first + 1 < range.end && unchanged(range.first))
                    ++range.first;
                while (range.first + 1 < range.end && unchanged(range.end - 1))
                    --range.end;
            }
        }
    };
}
