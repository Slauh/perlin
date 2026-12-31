#include "client/systems/entity/LightningBolt.hpp"

#include <gtest/gtest.h>

#include <algorithm>

TEST(LightningBolt, StrikesTheGroundWithAWidthInBlocks) {
    using namespace perlin;
    const glm::vec3 ground{10, 64, -20};
    for (const uint32_t seed : {0u, 1u, 77u, 0xFFFFFFFFu}) {
        std::vector<UiVertex> bolt;
        entity::AppendLightningBolt(bolt, ground, seed);
        ASSERT_FALSE(bolt.empty());
        EXPECT_EQ(bolt.size() % 4, 0u);
        float lowest = 1e9f, highest = -1e9f;
        size_t onGround = 0;
        for (const UiVertex& v : bolt) {
            lowest = std::min(lowest, v.y);
            highest = std::max(highest, v.y);
            if (v.y > ground.y)
                continue;
            ++onGround;
            EXPECT_LT(std::abs(v.x - ground.x), 1.0f) << "the bolt misses its place";
            EXPECT_LT(std::abs(v.z - ground.z), 1.0f);
        }
        EXPECT_FLOAT_EQ(lowest, ground.y);
        EXPECT_FLOAT_EQ(highest, ground.y + 128);
        EXPECT_EQ(onGround, 32u) << "four tubes with four sides";
    }
}
