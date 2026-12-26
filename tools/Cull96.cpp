// Compile with the Slang CPU output on the include path, once per shader revision.
#include "terrain_cull_cpu.cpp"
#include "client/systems/renderer/gpu/terrain/TerrainTiles.hpp"
#include <random>
#include <cstdio>
#include <vector>
#include <cstring>
struct Box {
    float minX, minY, minZ, maxX, maxY, maxZ;
    uint32_t bucket;
};
int main() {
    std::vector<SectionRecord_0> records;
    std::vector<Box> boxes;
    std::mt19937 rng(525);
    for (int z = -96; z <= 96; ++z)
        for (int x = -96; x <= 96; ++x) {
            if (x * x + z * z > 96 * 96)
                continue;
            for (unsigned j = 0; j < 4; ++j) {
                auto& r = records.emplace_back();
                r.chunkX_0 = x;
                r.chunkZ_0 = z;
                r.minX_0 = x * 16;
                r.minY_0 = j * 16;
                r.minZ_0 = z * 16;
                r.maxX_0 = r.minX_0 + 16;
                r.maxY_0 = r.minY_0 + 16;
                r.maxZ_0 = r.minZ_0 + 16;
                r.first_0 = static_cast<uint32_t>(records.size()) * 42;
                r.caveSlot_0 = 0;
                r.caveBit_0 = rng() % 32;
                for (int k = 0; k < 7; ++k)
                    r.faces_0[k] = 6;
                r.flags_0 = (42u << 8) | 254u;
                r.bucket_0 = rng() % 8 ? 0 : ~0u;
                boxes.push_back({r.minX_0, r.minY_0, r.minZ_0, r.maxX_0, r.maxY_0, r.maxZ_0, r.bucket_0});
            }
        }
    records.pop_back();
    boxes.pop_back();
    const uint32_t n = static_cast<uint32_t>(records.size()), capacity = n * 4;
    GlobalParams_0 g{};
    g.records_0 = {records.data(), n};
#ifndef BASELINE
    std::vector<TerrainTile_0> tiles;
    static_assert(sizeof(TerrainTile_0) == sizeof(perlin::gpu::TerrainTile));
    for (size_t i = 0; i < n; i += 32) {
        auto tile = perlin::gpu::BuildTerrainTile(
            std::span<const Box>(boxes).subspan(i, std::min(size_t(32), boxes.size() - i)));
        std::memcpy(&tiles.emplace_back(), &tile, sizeof(tile));
    }
    g.tiles_0 = {tiles.data(), tiles.size()};
#endif
    std::vector<uint32_t> history(n), early(capacity * 10), late(capacity * 5), counts(4);
    std::vector<uint32_t> shadow(capacity * 5);
    g.commandsShadow_0 = {shadow.data(), shadow.size()};
    uint32_t cave = 0xf7def7de;
    Vector<uint32_t, 2> bucket{0, capacity};
    g.caveBits_0 = {&cave, 1};
    g.buckets_0 = {&bucket, 1};
    g.visibility_0 = {history.data(), n};
    g.counts_0 = {counts.data(), 4};
    g.commandsEarly_0 = {early.data(), early.size()};
    g.commandsLate_0 = {late.data(), late.size()};
    CullParams_0 params{};
    PushData_0 push{};
    params.recordCount_0 = n;
    params.cullRadius_0 = 96;
    push.bucketCount_0 = 1;
    push.pad0_0 = capacity;
    // Exercise the projected-rectangle path using odd-sized depth levels.
    std::vector<float> depth;
    params.depthWidth_0 = 1919;
    params.depthHeight_0 = 1079;
    unsigned w = 1919, h = 1079;
    while (w > 1 || h > 1) {
        auto l = params.hizLevels_0++;
        params.hizOffsets_0[l / 4][l % 4] = static_cast<uint32_t>(depth.size());
        w = (w + 1) / 2;
        h = (h + 1) / 2;
        for (unsigned i = 0; i < w * h; ++i)
            depth.push_back(float(rng() % 1024) / 1024.f);
    }
    g.hiz_0 = {depth.data(), depth.size()};
    g.params_0 = &params;
    g.push_0 = &push;
    ComputeVaryingInput vi{};
    vi.endGroupID = {(n + 63) / 64, 1, 1};
    uint64_t hash = 14695981039346656037ull;
    auto feed = [&](const uint32_t* words, size_t count) {
        for (size_t i = 0; i < count; ++i)
            hash = (hash ^ words[i]) * 1099511628211ull;
    };
    for (unsigned f = 0; f < 120; ++f) {
        std::fill(counts.begin(), counts.end(), 0);
        float x = std::cos(.053f * f), z = std::sin(.053f * f);
        params.planes_0[0] = {x - z, 0, z + x, 0};
        params.planes_0[1] = {x + z, 0, z - x, 0};
        params.planes_0[2] = {x, .8f, z, -48};
        params.planes_0[3] = {x, -.8f, z, 48};
        params.planes_0[4] = {x, 0, z, 0};
        params.planes_0[5] = {-x, 0, -z, 1536};
        params.camera_0 = {float(int(f % 24) - 12), 48, 0, 0};
        params.options_0 = (f % 4) | ((f % 8) >> 2) * 8u | 16u | (f % 2) * 32u;
#ifndef BASELINE
        params.options_0 |= 64u;
#endif
        params.clipRow_0[0] = {-z, 0, x, 0};
        params.clipRow_0[1] = {0, 1, 0, -48};
        params.clipRow_0[2] = {0, 0, 0, 64};
        params.clipRow_0[3] = {x, 0, z, 0};
        if (f % 3)
            params.options_0 |= 4u;
        push.hizValid_0 = 1;
        push.mode_0 = f % 5 ? 1 : 0;
        csMain(&vi, nullptr, &g);
        if (push.mode_0 == 1) {
            push.mode_0 = 2;
            csMain(&vi, nullptr, &g);
        }
        push.mode_0 = 3;
        push.sliceFirst_0 = f % 37;
        push.sliceEnd_0 = n - f % 71;
        for (int k = 0; k < 6; ++k)
            push.shadowPlanes_0[k] = params.planes_0[k];
        push.shadowPlanes_0[0] = {-x, 0, z, 190.f};
        csMain(&vi, nullptr, &g);
        if (!counts[2] || counts[2] > capacity)
            return 2;
        feed(shadow.data(), counts[2] * 5);
        feed(counts.data(), 4);
        feed(history.data(), n);
        feed(early.data(), counts[0] * 5);
        feed(early.data() + capacity * 5, counts[3] * 5);
        feed(late.data(), counts[1] * 5);
        std::printf("%u %u %u %u %016llx\n", f, counts[0], counts[1], counts[3], (unsigned long long)hash);
    }
}
