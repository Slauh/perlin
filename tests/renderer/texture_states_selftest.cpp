#include "client/systems/renderer/gpu/device/TextureStates.hpp"

#include <gtest/gtest.h>
#include <random>
#include <unordered_map>

namespace {
    using conduit::state;
    using perlin::gpu::TextureStates;

    TEST(TextureStates, CollidingTextureSurvivesSlotReuse) {
        TextureStates states;
        constexpr uint32_t first = 17, second = first + 4093, third = second + 4093;
        EXPECT_FALSE(states.Find(first));
        EXPECT_EQ(states.Track(first), state::undefined);
        EXPECT_EQ(states.Find(first), state::undefined);
        states.Track(second) = state::shader_read;
        states.Erase(first);
        EXPECT_EQ(states.Track(second), state::shader_read);
        states.Track(third) = state::copy_dst;
        states.Track(second) = state::copy_src;
        EXPECT_EQ(states.Find(second), state::copy_src);
        EXPECT_EQ(states.Find(third), state::copy_dst);
        states.Erase(second);
        EXPECT_FALSE(states.Find(second));
        EXPECT_EQ(states.Track(third), state::copy_dst);
        states.Clear();
        EXPECT_FALSE(states.Find(third));
    }

    TEST(TextureStates, FullHandlesMatchTheReferenceMap) {
        TextureStates states;
        std::unordered_map<uint32_t, state> expected;
        std::mt19937 rng(481);
        for (int i = 0; i < 20000; ++i) {
            const auto generation = rng() % 3u;
            const auto slot = rng() % 256u;
            const auto key = static_cast<uint32_t>((generation << 24) | (slot + 4093u * (rng() % 5u)));
            const auto prior = states.Find(key);
            ASSERT_EQ(prior.has_value(), expected.contains(key));
            if (prior)
                ASSERT_EQ(*prior, expected.at(key));
            if (rng() % 3u == 0) {
                states.Erase(key);
                expected.erase(key);
            } else {
                const auto next = rng() % 2u ? state::shader_read : state::copy_dst;
                EXPECT_EQ(states.Track(key), expected[key]);
                states.Track(key) = next;
                expected[key] = next;
            }
        }
        for (const auto& [key, value] : expected)
            EXPECT_EQ(states.Find(key), value);
    }
}
