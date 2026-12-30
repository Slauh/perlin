#include "client/features/mods/PerformanceRules.hpp"

#include <gtest/gtest.h>
#include <limits>

namespace perlin {
    using namespace perlin::mods;

    static const auto kForever = cull::TimePoint::max();

    TEST(ModPerformance, TheLowestPaceCounts) {
        cull::Leases<abi::ChunkTune> tunes;
        EXPECT_EQ(performance::Merge(tunes), performance::BuildTune{});
        abi::ChunkTune one, two;
        one.maxMeshing = 4;
        one.uploadMs = 3;
        two.maxMeshing = 2;
        two.maxUploads = 5;
        tunes.Set("one", one, kForever);
        tunes.Set("two", two, kForever);
        EXPECT_EQ(performance::Merge(tunes), (performance::BuildTune{2, 5, 3, false}));
        tunes.Drop("two");
        EXPECT_EQ(performance::Merge(tunes), (performance::BuildTune{4, -1, 3, false}));
    }

    TEST(ModPerformance, RefusesPacesThatWouldStopTheWorld) {
        abi::ChunkTune tune;
        EXPECT_TRUE(performance::Keeps(tune));
        EXPECT_TRUE(performance::Valid(tune, 0));
        tune.pause = true;
        EXPECT_FALSE(performance::Keeps(tune));
        EXPECT_FALSE(performance::Valid(tune, 0)) << "a pause without an end";
        EXPECT_FALSE(performance::Valid(tune, 201));
        EXPECT_TRUE(performance::Valid(tune, 200));
        for (const float ms : {0.0f, 0.05f, 17.0f, std::numeric_limits<float>::quiet_NaN()}) {
            abi::ChunkTune bad;
            bad.uploadMs = ms;
            EXPECT_FALSE(performance::Valid(bad, 0)) << ms;
        }
        abi::ChunkTune none;
        none.maxMeshing = 0;
        EXPECT_FALSE(performance::Valid(none, 0));
    }

    TEST(ModPerformance, RatesNameTypesAndDistances) {
        performance::Rates rates(2);
        rates[0].type = "cow";
        rates[0].fps = 10;
        rates[0].minDistance = 8;
        rates[1].fps = 20;
        EXPECT_TRUE(performance::Valid(rates));
        cull::Leases<performance::Rates> lists;
        lists.Set("mod", rates, kForever);
        const auto merged = performance::Merge(lists);
        ASSERT_EQ(merged.size(), 2);
        EXPECT_EQ(merged[0].type, "minecraft:cow");
        EXPECT_EQ(merged[0].distanceSquared, 64);
        EXPECT_NEAR(merged[0].seconds, 0.1, 1e-6);
        EXPECT_TRUE(merged[1].type.empty());
        rates[1].fps = 0;
        EXPECT_FALSE(performance::Valid(rates)) << "never building a pose again";
    }
}
