// Standalone CPU comparison of the streaming-frame planner and tile rejection.
#include "client/systems/renderer/gpu/terrain/NearStreamGrid.hpp"
#include "client/systems/renderer/gpu/terrain/NearStreamPlan.hpp"
#include "client/systems/renderer/gpu/terrain/TerrainTiles.hpp"
#include "client/systems/gfx/FrustumPlanes.hpp"
#include <chrono>
#include <cstdio>
#include <random>
#include <unordered_map>
using namespace perlin::gpu;
struct Record {
    float minX, minY, minZ;
    uint32_t first;
    float maxX, maxY, maxZ;
    uint32_t bucket;
    uint32_t faces[7]{6, 6, 6, 6, 6, 6, 6}, flags{}, extra[4]{};
};
static_assert(sizeof(Record) == 80);
int main() {
    std::mt19937 rng(96);
    std::unordered_map<int, RecordBlock> blocks;
    NearStreamGrid<RecordBlock> grid;
    std::vector<Record> records;
    constexpr unsigned buckets = 3 * 256;
    for (int x = -96; x <= 96; ++x)
        for (int z = -96; z <= 96; ++z) {
            if (x * x + z * z > 96 * 96)
                continue;
            unsigned start = records.size();
            float a = x * 16, b = z * 16;
            unsigned base = 3 * (rng() % 256);
            for (unsigned i = 0; i < 8; ++i)
                records.push_back(
                    {a, float(i * 16), b, 0, a + 16, float(i * 16 + 16), b + 16, base + (i >= 6)});
            auto& block = blocks[x * 512 + z];
            block = SummarizeRecords(std::span<const Record>(records).subspan(start), start);
            grid.Add(block);
        }
    using Clock = std::chrono::steady_clock;
    std::vector<double> times[2];
    NearStreamPlan plan[2];
    auto span = std::span<const Record>(records);
    for (int frame = 0; frame < 620; ++frame) {
        float camera[] = {float(frame * 17 % 3200 - 1600), float(frame % 140),
                          float(frame * 37 % 3200 - 1600)};
        if (frame % 71 == 0)
            camera[0] = 128;
        for (int j = 0; j < 2; ++j) {
            int k = (frame + j) % 2;
            auto start = Clock::now();
            if (k)
                plan[k].BuildSpatial(span, grid, camera, buckets, 3, 0);
            else
                plan[k].BuildUncached(span, blocks, camera, buckets, 3, 0, true);
            if (frame >= 20)
                times[k].push_back(std::chrono::duration<double, std::micro>(Clock::now() - start).count());
        }
        for (unsigned b = 0; b < buckets; ++b)
            if (plan[0].Near(b) != plan[1].Near(b) || plan[0].Far(b) != plan[1].Far(b))
                return 1;
        auto it = blocks.find((frame % 99 - 49) * 512 + frame % 71 - 35);
        if (it != blocks.end()) {
            grid.Remove(it->second);
            auto node = blocks.extract(it);
            if (frame % 3)
                grid.Add(blocks.insert(std::move(node)).position->second);
        }
    }
    for (auto& t : times) {
        std::sort(t.begin(), t.end());
        std::printf("%s 600 samples median %.3f us p99 %.3f us\n", &t == times ? "full scan" : "grid", t[299],
                    t[593]);
    }
    records.pop_back();
    uint64_t rejected = 0, total = 0;
    for (auto& r : records)
        if (rng() % 8 == 0)
            r.bucket = ~0u;
    for (int f = 0; f < 120; ++f) {
        float a = std::cos(f * .053f), b = std::sin(f * .053f);
        float planes[6][4] = {{a - b, 0, b + a, 0}, {a + b, 0, b - a, 0}, {a, .8f, b, -64},
                              {a, -.8f, b, 64},     {a, 0, b, 0},         {-a, 0, -b, 1536}};
        size_t seen = 0, expected = 0;
        auto visible = [&](const RecordBlock& b) {
            return perlin::FrustumVisible(planes, b.lo[0], b.lo[1], b.lo[2], b.hi[0], b.hi[1], b.hi[2]);
        };
        for (const auto& [key, b] : blocks)
            expected += visible(b);
        grid.Visible(planes, [&](const RecordBlock& b, uint8_t mask) {
            seen += !mask || visible(b);
        });
        if (expected != seen)
            return 3;
        for (size_t i = 0; i < records.size(); i += 32) {
            auto range =
                std::span<const Record>(records).subspan(i, std::min(size_t(32), records.size() - i));
            auto t = BuildTerrainTile(range);
            bool pass =
                !t.bounded || perlin::FrustumVisible(planes, t.minX, t.minY, t.minZ, t.maxX, t.maxY, t.maxZ);
            unsigned j = 0;
            for (auto& r : range) {
                bool keep = pass && (t.live & (1u << j++));
                bool inside = perlin::FrustumVisible(planes, r.minX, r.minY, r.minZ, r.maxX, r.maxY, r.maxZ);
                if ((inside && r.bucket != ~0u) != (keep && inside))
                    return 2;
                rejected += !keep;
                ++total;
            }
        }
    }
    std::printf("records %zu, tile checks %llu, rejected before record test %llu, zero mismatches\n",
                records.size(), (unsigned long long)total, (unsigned long long)rejected);
}
