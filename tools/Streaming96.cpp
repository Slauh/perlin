// Compile against either R3 (-DPERLIN_R3) or the matching Perlin and Conduit headers.
#include "client/systems/renderer/gpu/terrain/NearStreamGrid.hpp"
#include "client/systems/renderer/gpu/terrain/NearStreamPlan.hpp"
#include "client/systems/attachable/Pose.hpp"
#include "client/systems/entity/NametagLayout.hpp"
#ifndef PERLIN_R3
#include "client/systems/renderer/gpu/transfer/UploadRegions.hpp"
#endif
#include "client/systems/renderer/gpu/terrain/DistantTerrainOrder.hpp"
#include "client/systems/renderer/gpu/terrain/TranslucentSort.hpp"
#include "client/systems/renderer/gpu/terrain/FixedCullPlan.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <random>
#include <unordered_map>
using namespace perlin::gpu;

struct Record {
    float minX, minY, minZ, maxX, maxY, maxZ;
    uint32_t bucket, flags = 0;
    uint32_t faces[7]{6, 6, 6, 6, 6, 6, 6};
};
struct Write {
    struct {
        uint32_t value;
    } buffer;
    uint32_t state;
    uint64_t offset, bytes, source, staged;
};

template <class Prepare, class Work> void Measure(const char* label, Prepare prepare, Work work) {
    using Clock = std::chrono::steady_clock;
    std::vector<double> times;
    uint64_t hash = 0;
    for (unsigned i = 0; i < 330; ++i) {
        prepare(i);
        auto t = Clock::now();
        hash = hash * 131 + work(i);
        auto dt = Clock::now() - t;
        if (i >= 30)
            times.push_back(std::chrono::duration<double, std::micro>(dt).count());
    }
    std::ranges::sort(times);
    std::printf("%s %.3f %.3f %llx\n", label, times[149], times[296], (unsigned long long)hash);
}

int main() {
    std::mt19937 rng(893);
    std::unordered_map<int, RecordBlock> blocks;
    std::vector<Record> records;
    NearStreamGrid<RecordBlock> grid;
    constexpr uint32_t buckets = 768;
    for (int x = -96; x <= 96; ++x)
        for (int z = -96; z <= 96; ++z) {
            if (x * x + z * z > 96 * 96)
                continue;
            const uint32_t start = static_cast<uint32_t>(records.size());
            const uint32_t base = 3u * ((x + 96) / 13 + 16 * ((z + 96) / 13));
            for (uint32_t j = 0; j < 8; ++j)
                records.push_back({x * 16.f, j * 16.f, z * 16.f, x * 16.f + 16, j * 16.f + 16, z * 16.f + 16,
                                   base + j / 3});
            auto& b = blocks[start / 8];
            b = SummarizeRecords(std::span<const Record>(records).subspan(start, 8), start);
            grid.Add(b);
        }
    NearStreamPlan plan;
    auto noSetup = [](unsigned) {};
    Measure("edit_rebuild", noSetup, [&](unsigned frame) {
        auto& b = blocks.at(rng() % blocks.size());
        grid.Remove(b);
        for (auto& r : std::span(records).subspan(b.start, b.size)) {
            r.minY = float(int(rng() % 20) - 5) * 16;
            r.maxY = r.minY + 16;
            r.bucket = 3 * (rng() % 256);
        }
        // Ranges for a column are grouped by layer.
        for (uint32_t i = 0; i < 8; ++i)
            records[b.start + i].bucket = records[b.start].bucket + i / 3;
        b = SummarizeRecords(std::span<const Record>(records).subspan(b.start, 8), b.start);
        grid.Add(b);
#ifdef PERLIN_R3
        plan.Rebuild(blocks, records.size(), buckets, 3, 0);
#else
        plan.RebuildSpatial(grid,records.size(),buckets,3,0);
#endif
        float planes[6][4]{{1, 0, 0, float(int(frame) * 5 - 800)}, {0, 0, -1, 230}, {0, -1, 0, 90}};
        float eye[3]{float(frame), 50, 0};
        plan.BuildSpatial(std::span<const Record>(records), grid, eye, buckets, 3, 0, planes);
        uint64_t h = 0;
        for (uint32_t i = 0; i < buckets; ++i)
            h = h * 31 + plan.MayDraw(i) + 2 * plan.Near(i) + 4 * plan.Far(i) +
                8 * plan.CommandLimit(i, true, 5000);
        return h;
    });
    std::vector<Write> writes(4096);
    std::vector<const Write*> order;
    Measure(
        "buffer_order",
        [&](unsigned) {
            order.clear();
            for (auto& w : writes) {
                w.buffer.value = 1 + rng() % 24;
                w.offset = uint64_t(rng() % 65536) * 256;
                order.push_back(&w);
            }
        },
        [&](unsigned i) {
#ifdef PERLIN_R3
            auto less = [](auto a, auto b) {
                return std::tie(a->buffer.value, a->offset) < std::tie(b->buffer.value, b->offset);
            };
            if (!std::is_sorted(order.begin(), order.end(), less))
                std::sort(order.begin(), order.end(), less);
#else
            perlin::gpu::upload::OrderBufferWrites(order);
#endif
            return order[i]->offset + order[i]->buffer.value;
        });
    struct Chunk {
        int page;
        uint32_t vOff;
        std::array<uint32_t, 1> iOff, layerCount;
    };
    struct Visible {
        const Chunk* chunk;
    };
    std::unordered_map<int, Chunk> chunks, lods;
    std::vector<Visible> visible;
    for (int i = 0; i < 12288; ++i) {
        auto& c = chunks[i];
        c = {i % 96, uint32_t(i) * 64, {uint32_t(i) * 96}, {96}};
        visible.push_back({&c});
    }
    DistantTerrainOrder distant;
    Measure(
        "distant_order",
        [&](unsigned) {
            std::shuffle(visible.begin(), visible.end(), rng);
            distant.Invalidate();
        },
        [&](unsigned frame) {
            distant.Build(std::span<const Visible>(visible));
            if (!distant.CanStream(std::span<const Visible>(visible), -1, 0))
                std::abort();
            return visible[distant.Indices()[frame]].chunk->vOff;
        });
    std::vector<CullColumn<Chunk>> columns;
    Measure("fixed_order", noSetup, [&](unsigned frame) {
        OrderCullColumns(chunks, lods, columns);
        return columns[frame].chunk->vOff;
    });
    std::vector<QuadSortKey> quads(4096);
    Measure(
        "translucent",
        [&](unsigned) {
            for (uint32_t i = 0; i < quads.size(); ++i)
                quads[i] = {float(4096 + rng() % 2048), i};
        },
        [&](unsigned frame) {
            SortQuadKeys(quads);
            return quads[frame].second;
        });
    for (unsigned size : {16, 128, 512}) {
        perlin::attachable::Pose pose;
        std::vector<std::string> names;
        for (unsigned i = 0; i < size; ++i)
            names.push_back("rig_joint_" + std::to_string(i));
        Measure(("pose_" + std::to_string(size)).c_str(), noSetup, [&](unsigned frame) {
            pose.clear();
            uint64_t h = 0;
            for (const auto& name : names)
                pose.appendUnique(name);
            for (unsigned i = 0; i < 4 * size; ++i)
                h = h * 31 + pose.slot(names[(i + frame) % size]);
            return h;
        });
    }
#ifndef PERLIN_R3
    for (unsigned test = 0; test < 200; ++test) {
        for (uint32_t i = 0; i < quads.size(); ++i)
            quads[i] = {float(rng() % (1u << (test % 30))), i};
        auto expected = quads;
        std::stable_sort(expected.begin(), expected.end(), [](auto a, auto b) {
            return a.first > b.first;
        });
        SortQuadDistances(quads);
        if (expected != quads)
            return 6;
    }
    using namespace perlin::entity;
    std::vector<NametagLayout> cache;
    NametagLayout overflow;
    NametagLayout::Key key{1, 2, false, true, false};
    auto& label = SelectNametagLayout(cache, overflow, key, "tag", "", 1);
    label.key = key;
    label.text = "tag";
    if (&SelectNametagLayout(cache, overflow, key, "tag", "", 1) != &label ||
        &SelectNametagLayout(cache, overflow, key, "tag", "different", 1) == &label ||
        &SelectNametagLayout(cache, overflow, key, std::string(257, 'a'), "", 2) != &overflow)
        return 2;
    ++key.revision;
    if (&SelectNametagLayout(cache, overflow, key, "tag", "", 1) == &label)
        return 3;
    perlin::attachable::Pose pose;
    for (int i = 0; i < 200; ++i)
        pose[std::to_string(i)].scale.x = float(i);
    auto other = pose;
    for (int i = 0; i < 90; ++i) {
        other.erase(std::to_string(i));
        if (other.contains(std::to_string(i)) || !pose.contains(std::to_string(i)))
            return 4;
        other["replacement" + std::to_string(i)].scale.x = 1000.f;
        for (int j = i + 1; j < 200; ++j)
            if (other.at(std::to_string(j)).scale.x != j)
                return 5;
    }
#endif
}
