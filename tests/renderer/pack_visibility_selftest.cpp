#include "client/systems/renderer/gpu/pack/PackVisibilityPolicy.hpp"
#include "client/systems/gfx/FrustumPlanes.hpp"
#include <gtest/gtest.h>
#include <initializer_list>

TEST(PackVisibility, ShadowRuns) {
    using namespace perlin;
    using namespace perlin::gpu;
    struct Frustum {
        float planes[6][4]{};
    };
    struct Run {
        uint32_t page, first, count;
    };
    std::vector<Run> input{{1, 12, 6}, {0, 6, 6}, {1, 6, 6}}, prior, output;
    EXPECT_TRUE(UpdateShadowRuns(input, prior, output));
    ASSERT_EQ(output.size(), 2);
    EXPECT_EQ(output[1].first, 6);
    EXPECT_EQ(output[1].count, 12);
    EXPECT_FALSE(UpdateShadowRuns(input, prior, output));
    input[0].page = 2;
    EXPECT_TRUE(UpdateShadowRuns(input, prior, output));
    ASSERT_EQ(output.size(), 3);
    input[0].count = 18;
    EXPECT_TRUE(UpdateShadowRuns(input, prior, output));
    EXPECT_EQ(output.back().count, 18);
    input.clear();
    EXPECT_TRUE(UpdateShadowRuns(input, prior, output));
    EXPECT_TRUE(output.empty());
}

TEST(PackVisibility, ShadowComparisonIncludesEveryRunAndIgnoresUnrelatedState) {
    using namespace perlin::gpu;
    struct Run {
        uint32_t page, first, count;
    };
    std::vector<Run> a(128, {2, 60, 30}), b = a;
    EXPECT_TRUE(SameShadowRuns(a, b));
    for (auto& run : b) {
        for (auto member : {&Run::page, &Run::first, &Run::count}) {
            ++(run.*member);
            EXPECT_FALSE(SameShadowRuns(a, b));
            --(run.*member);
        }
    }
    b.pop_back();
    EXPECT_FALSE(SameShadowRuns(a, b));
    struct Extended {
        uint32_t page, first, count, extra;
    };
    std::vector<Extended> left(8, {2, 60, 30, 0}), right(8, {2, 60, 30, 1});
    EXPECT_TRUE(SameShadowRuns(left, right));
}

TEST(PackVisibility, IndirectPagePlanRequiresAnUnchangedCachedSelection) {
    using namespace perlin::gpu;
    struct Run {
        uint32_t page;
    };
    uint64_t revision = 0;
    std::vector<Run> runs, source{{1}, {1}, {2}};
    std::vector<PackPageSpan> spans;
    const auto gather = [&](const std::vector<Run>& view, uint64_t current) {
        if (UpdatePackRuns(runs, std::span<const Run>(view), current, revision))
            spans.clear();
    };
    gather(source, 1);
    ASSERT_EQ(PackIndirectSpans(runs, spans), 2u);
    gather(source, 1);
    ASSERT_EQ(spans.size(), 2u);
    source[1].page = 3;
    gather(source, 2);
    EXPECT_TRUE(spans.empty());
    ASSERT_EQ(PackIndirectSpans(runs, spans), 0u);
    runs[1].page = 2;
    gather(runs, 0);
    EXPECT_TRUE(spans.empty());
    EXPECT_EQ(PackIndirectSpans(runs, spans), 2u);
    runs[0].page = 2;
    gather(runs, 0);
    EXPECT_TRUE(spans.empty());
    EXPECT_EQ(PackIndirectSpans(runs, spans), 3u);
    gather({}, 3);
    EXPECT_TRUE(runs.empty());
    EXPECT_TRUE(spans.empty());
}

TEST(PackVisibility, PaddedFrustum) {
    using namespace perlin;
    using namespace perlin::gpu;
    struct Frustum {
        float planes[6][4]{};
    };
    Frustum f{};
    f.planes[0][0] = 1.0f;
    auto padded = PackTerrainFrustum(f, true);
    EXPECT_FALSE(FrustumVisible(f.planes, -3, 0, 0, -1, 1, 1));
    EXPECT_TRUE(FrustumVisible(padded.planes, -3, 0, 0, -1, 1, 1));
    EXPECT_FALSE(FrustumVisible(padded.planes, -4, 0, 0, -3, 1, 1));
    auto disabled = PackTerrainFrustum(f, false);
    EXPECT_TRUE(FrustumVisible(disabled.planes, -1000, 0, 0, -999, 1, 1));
    for (bool programmable : {false, true})
        for (bool requested : {false, true})
            for (bool valid : {false, true})
                EXPECT_EQ(PackViewShadowCull(programmable, requested, valid),
                          (!programmable && requested && valid));
}

TEST(PackVisibility, ShadowSelectionIsCached) {
    using namespace perlin;
    using namespace perlin::gpu;
    PackShadowSelection s{};
    std::optional<PackShadowSelection> cache;
    EXPECT_NE(cache, s);
    cache = s;
    EXPECT_EQ(cache, s);
    const auto changed = [&](auto update) {
        auto other = s;
        update(other);
        EXPECT_NE(cache, other);
    };
    changed([](auto& k) {
        ++k.epoch;
    });
    changed([](auto& k) {
        k.partial = true;
    });
    changed([](auto& k) {
        k.translucent = true;
    });
    changed([](auto& k) {
        k.programmable = true;
    });
    changed([](auto& k) {
        k.camZ = 0.001f;
    });
    changed([](auto& k) {
        k.lightPlanes[3][2] = 0.01;
    });
    changed([](auto& k) {
        k.viewPlanes[5][3] = 1;
    });
    changed([](auto& k) {
        k.shifts[2] = 1;
    });
    changed([](auto& k) {
        k.cacheSolid = true;
    });
    cache.reset();
    EXPECT_NE(cache, s);
}

TEST(PackVisibility, PreservePageOrderAndCompactIndirectOffsets) {
    using namespace perlin::gpu;
    struct Run {
        unsigned page;
    };
    std::vector<Run> runs{{0}, {1}, {1}, {2}, {1}, {1}, {1}, {0}};
    std::vector<PackPageSpan> spans;
    ASSERT_EQ(PackIndirectSpans(runs, spans), 5u);
    ASSERT_EQ(spans.size(), 5u);
    const size_t ends[]{1, 3, 4, 7, 8}, offsets[]{0, 0, 2, 2, 5};
    for (size_t i = 0; i < spans.size(); ++i) {
        EXPECT_EQ(spans[i].end, ends[i]);
        EXPECT_EQ(spans[i].command, offsets[i]);
    }
    runs.clear();
    EXPECT_EQ(PackIndirectSpans(runs, spans), 0u);
    EXPECT_TRUE(spans.empty());
}
TEST(PackVisibility, ShadowCacheIncludesEveryCasterAfterCameraTravel) {
    for (float center : {-30000000.f, -250.f, 0.f, 31000000.f})
        for (float reach : {36.f, 216.f, 512.f, 1536.f})
            for (int x = -1800; x <= 1800; x += 8)
                for (int z = -1800; z <= 1800; z += 8) {
                    const float px = center + x, pz = center + z;
                    const float dx = std::max(0.f, std::abs(px - center) - 32.f);
                    const float dz = std::max(0.f, std::abs(pz - center) - 32.f);
                    if (dx * dx + dz * dz <= reach * reach)
                        ASSERT_TRUE(perlin::gpu::ShadowColumnCandidate(px, pz, center, center, reach));
                }
}
