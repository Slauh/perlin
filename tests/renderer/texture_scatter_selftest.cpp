// Animated atlas tiles are written by a compute scatter instead of one copy per
// mip and layer. The packed job buffer, applied as the shader applies it, must
// give exactly the image that ordinary texture copies give.
#include "client/systems/renderer/gpu/transfer/TextureScatter.hpp"

#include <gtest/gtest.h>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

using namespace perlin::gpu;

TEST(TextureScatter, SmallD3D12AtlasCopiesRequireLiveTransfersWithoutConcurrentCompute) {
    EXPECT_TRUE(PreferAtlasCopies(true, true, false, 16));
    EXPECT_TRUE(PreferAtlasCopies(true, true, false, 32));
    EXPECT_FALSE(PreferAtlasCopies(true, true, false, 64));
    EXPECT_FALSE(PreferAtlasCopies(true, true, false, 0));
    EXPECT_FALSE(PreferAtlasCopies(false, true, false, 32));
    EXPECT_FALSE(PreferAtlasCopies(true, false, false, 32));
    EXPECT_FALSE(PreferAtlasCopies(true, true, true, 32));
}

TEST(TextureScatter, PreservesTheStableOrderAcrossAtlasPagesAndDispatchLimits) {
    std::vector<ScatterWrite> writes;
    std::vector<uint32_t> order, expected;
    std::vector<ScatterBatch> batches;
    for (uint32_t pages : {1u, 2u, 5u, 6u}) {
        writes.clear();
        for (uint32_t i = 0; i < 80; ++i)
            writes.push_back({UINT32_MAX - i % pages, (i / pages) % 4, i, 0, 0, 1, 1, i * 4});
        for (uint32_t mip : {15u, 16u}) {
            writes.back().mip = mip;
            expected.clear();
            for (uint32_t i = 0; i < writes.size(); ++i)
                expected.push_back(i);
            std::stable_sort(expected.begin(), expected.end(), [&](uint32_t a, uint32_t b) {
                return std::tie(writes[a].texture, writes[a].mip) <
                       std::tie(writes[b].texture, writes[b].mip);
            });
            PlanScatterBatches(writes, order, batches, 3);
            EXPECT_EQ(order, expected);
            for (const auto& batch : batches)
                EXPECT_LE(batch.count, 3u);
        }
    }
}

TEST(TextureScatter, MatchesTheReference) {
    // The shader stores float(byte) / 255 to an RGBA8 UNORM texel. Graphics APIs
    // convert with round-to-nearest, which must give the byte back exactly.

    for (uint32_t v = 0; v < 256; ++v) {
        const float stored = static_cast<float>(v) / 255.0f;
        EXPECT_EQ(static_cast<uint32_t>(std::nearbyint(stored * 255.0f)), v);
        EXPECT_NEAR(stored * 255.0f, static_cast<float>(v), 0.01f);
    }

    std::mt19937 rng(77);
    ScatterCoverage coverage;
    {
        ScatterWrite w{1, 0, 0, 15, 15, 2, 2, 0};
        EXPECT_FALSE(coverage.MayOverlap(w, true));
        w.x = w.y = 16;
        EXPECT_TRUE(coverage.MayOverlap(w, false));
        w.width = 512;
        EXPECT_TRUE(coverage.MayOverlap(w, false));
        w.width = 1;
        w.x = 500;
        EXPECT_TRUE(coverage.MayOverlap(w, false));
        EXPECT_FALSE(coverage.MayOverlap(w, true));
    }
    for (int round = 0; round < 200; ++round) {
        const uint32_t textures = 1 + rng() % 3, layers = 1 + rng() % 40, tile = 1u << (rng() % 6);
        const uint32_t mips = 1 + static_cast<uint32_t>(std::log2(tile));
        // images[texture][mip] holds layers * size * size texels.
        std::vector<std::vector<std::vector<uint32_t>>> viaCopy(textures), viaScatter;
        for (auto& t : viaCopy) {
            t.resize(mips);
            for (uint32_t m = 0; m < mips; ++m) {
                const uint32_t s = std::max(1u, tile >> m);
                t[m].resize(size_t{layers} * s * s);
                for (auto& texel : t[m])
                    texel = rng();
            }
        }
        viaScatter = viaCopy;

        std::vector<ScatterWrite> writes;
        std::vector<uint8_t> pixels;
        const uint32_t count = rng() % 300;
        for (uint32_t i = 0; i < count; ++i) {
            ScatterWrite w;
            w.texture = rng() % textures;
            w.mip = rng() % mips;
            w.layer = rng() % layers;
            const uint32_t s = std::max(1u, tile >> w.mip);
            w.width = 1 + rng() % s;
            w.height = 1 + rng() % s;
            w.x = rng() % (s - w.width + 1);
            w.y = rng() % (s - w.height + 1);
            bool overlaps = false;
            for (const ScatterWrite& other : writes)
                overlaps = overlaps || ScatterWritesOverlap(w, other);
            EXPECT_TRUE(coverage.MayOverlap(w, writes.empty()) || !overlaps);
            if (overlaps)
                continue; // the renderer turns overlapping writes into ordinary copies
            w.byteOffset = pixels.size();
            const uint32_t stride = w.width + i % 2;
            std::vector<uint32_t> texels(stride * w.height);
            for (auto& pixel : texels)
                pixel = rng();
            AppendScatterPixels(pixels, reinterpret_cast<const uint8_t*>(texels.data()), w.width, w.height,
                                stride * 4);
            writes.push_back(w);
            auto& image = viaCopy[w.texture][w.mip];
            for (uint32_t y = 0; y < w.height; ++y)
                for (uint32_t x = 0; x < w.width; ++x)
                    image[(size_t{w.layer} * s + w.y + y) * s + w.x + x] = texels[size_t{y} * stride + x];
        }

        std::vector<uint32_t> order;
        std::vector<ScatterBatch> batches;
        const uint32_t maxJobs = round % 2 ? 7 : kScatterMaxJobs;
        PlanScatterBatches(writes, order, batches, maxJobs);
        uint32_t covered = 0;

        for (const ScatterBatch& b : batches) {
            EXPECT_GE(b.count, 1);
            EXPECT_LE(b.count, maxJobs);
            EXPECT_EQ(b.first, covered);
            uint64_t words = uint64_t{b.count} * kScatterJobWords;
            for (uint32_t j = 0; j < b.count; ++j) {
                const ScatterWrite& w = writes[order[b.first + j]];
                EXPECT_EQ(w.texture, b.texture);
                EXPECT_EQ(w.mip, b.mip);
                EXPECT_LE(w.width, b.maxWidth);
                EXPECT_LE(w.height, b.maxHeight);
                words += uint64_t{w.width} * w.height;
            }
            EXPECT_EQ(words, b.words);
            covered += b.count;
            std::vector<uint32_t> packed(b.words);
            PackScatterBatch(b, order, writes, pixels, packed.data());
            const uint32_t s = std::max(1u, tile >> b.mip);
            ApplyScatterBatch(packed, b.count, s, s, viaScatter[b.texture][b.mip]);
        }

        EXPECT_EQ(covered, writes.size());
        EXPECT_EQ(viaScatter, viaCopy);
    }

    ScatterWrite a{1, 0, 2, 0, 0, 4, 4, 0}, b = a;
    b.x = 4;
    EXPECT_FALSE(ScatterWritesOverlap(a, b));
    b.x = 3;
    EXPECT_TRUE(ScatterWritesOverlap(a, b));
    b.layer = 3;
    EXPECT_FALSE(ScatterWritesOverlap(a, b));
}
