#include "client/systems/resources/TextureAnimation.hpp"
#include "client/systems/resources/TextureLoader.hpp"

#include <algorithm>
#include <gtest/gtest.h>

namespace {
    using namespace perlin;

    // A sheet whose frame N has the value 10 * N in every channel but alpha.
    Texture Sheet(int frames, int side = 2) {
        Texture sheet;
        sheet.width = side;
        sheet.height = side * frames;
        for (int frame = 0; frame < frames; ++frame)
            for (int i = 0; i < side * side; ++i)
                sheet.pixels.insert(sheet.pixels.end(),
                                    {static_cast<uint8_t>(frame * 10), static_cast<uint8_t>(frame * 10),
                                     static_cast<uint8_t>(frame * 10), 255});
        return sheet;
    }

    TEST(TextureAnimation, NeedsItsSection) {
        EXPECT_EQ(ParseTextureAnimation(R"({"texture": {"blur": false}})", 16, 64), nullptr);
        EXPECT_EQ(ParseTextureAnimation("not json", 16, 64), nullptr);
        EXPECT_EQ(ParseTextureAnimation(R"({"animation": {"height": 128}})", 16, 64), nullptr);
    }

    TEST(TextureAnimation, PlaysEveryFrameForATickByDefault) {
        const auto animation = ParseTextureAnimation(R"({"animation": {}, "blur": false})", 32, 1024);
        ASSERT_NE(animation, nullptr);
        EXPECT_EQ(animation->steps.size(), 32u);
        for (uint64_t tick = 0; tick < 70; ++tick)
            EXPECT_EQ(animation->At(tick).current, static_cast<int>(tick % 32));
    }

    TEST(TextureAnimation, HoldsAFrameForItsOwnTime) {
        const auto animation = ParseTextureAnimation(
            R"({"animation": {"frametime": 2, "frames": [0, {"index": 2, "time": 5}, 1, 99]}})", 16, 48);
        ASSERT_NE(animation, nullptr);
        std::vector<int> shown;
        for (uint64_t tick = 0; tick < 10; ++tick)
            shown.push_back(animation->At(tick).current);
        EXPECT_EQ(shown, (std::vector<int>{0, 0, 2, 2, 2, 2, 2, 1, 1, 0}));
    }

    TEST(TextureAnimation, BlendsTowardsTheNextFrame) {
        Texture sheet = Sheet(2);
        sheet.animation = ParseTextureAnimation(R"({"animation": {"frametime": 2, "interpolate": true}})",
                                                sheet.width, sheet.height);
        const auto frames = TextureFrames::FromSheet(sheet);
        ASSERT_NE(frames, nullptr);
        std::vector<uint8_t> shown;
        std::vector<int> values;
        for (uint64_t tick = 0; tick < 4; ++tick) {
            frames->Write(tick, shown);
            values.push_back(shown[0]);
        }
        EXPECT_EQ(values, (std::vector<int>{0, 5, 10, 5}));
        EXPECT_FALSE(frames->Write(3, shown)) << "the picture is already there";
    }

    TEST(TextureAnimation, ReadsFramesSideBySide) {
        const auto animation = ParseTextureAnimation(R"({"animation": {"width": 8, "height": 8}})", 16, 16);
        ASSERT_NE(animation, nullptr);
        EXPECT_EQ(animation->steps.size(), 4u);
        EXPECT_EQ(animation->Offset(1, 16), 8u * 4);
        EXPECT_EQ(animation->Offset(2, 16), 8u * 16 * 4);
    }

    TEST(TextureAnimation, KeepsTheEdgesOfASmallFrameBesideALargeOne) {
        Texture sheet = Sheet(2);
        // The first frame only draws its left column, the second one draws everything.
        sheet.pixels[1 * 4 + 3] = sheet.pixels[3 * 4 + 3] = 0;
        sheet.animation = ParseTextureAnimation(R"({"animation": {}})", sheet.width, sheet.height);
        const auto frames = TextureFrames::FromSheet(sheet);
        ASSERT_NE(frames, nullptr);
        EXPECT_TRUE(frames->Edge(0, 0, 1, 0)) << "the wide frame must not open the side of the narrow one";
        EXPECT_TRUE(frames->Edge(1, 0, 1, 0));
        EXPECT_FALSE(frames->Edge(1, 0, -1, 0));
        EXPECT_FALSE(frames->Edge(0, 0, 0, 1));
    }

    TEST(TextureAnimation, LeavesOneFrameAndKeepsTheRest) {
        Texture sheet = Sheet(3);
        sheet.pixels[3] = 0;
        sheet.animation =
            ParseTextureAnimation(R"({"animation": {"frames": [2, 0]}})", sheet.width, sheet.height);
        TakeFirstFrame(sheet);
        EXPECT_EQ(sheet.width, 2);
        EXPECT_EQ(sheet.height, 2);
        EXPECT_EQ(sheet.pixels[0], 20);
        ASSERT_NE(sheet.frames, nullptr);

        Texture plain = Sheet(3);
        TakeFirstFrame(plain);
        EXPECT_EQ(plain.height, 2);
        EXPECT_EQ(plain.frames, nullptr);
    }

    TEST(TextureAnimation, UsesTheOnlyListedFrame) {
        Texture sheet = Sheet(3);
        sheet.animation =
            ParseTextureAnimation(R"({"animation": {"frames": [2]}})", sheet.width, sheet.height);

        TakeFirstFrame(sheet);

        EXPECT_EQ(sheet.width, 2);
        EXPECT_EQ(sheet.height, 2);
        ASSERT_EQ(sheet.pixels.size(), 16u);
        EXPECT_EQ(sheet.pixels[0], 20);
        EXPECT_EQ(sheet.frames, nullptr);
    }

    TEST(TextureAnimation, UploadsTheFirstSampleEvenIfItIsTransparent) {
        Texture sheet = Sheet(2);
        std::fill(sheet.pixels.begin() + 16, sheet.pixels.end(), 0);
        sheet.animation = ParseTextureAnimation(R"({"animation": {}})", sheet.width, sheet.height);
        const auto frames = TextureFrames::FromSheet(sheet);
        ASSERT_NE(frames, nullptr);
        std::vector<uint8_t> shown;

        EXPECT_TRUE(frames->Write(1, shown));
        EXPECT_EQ(shown, std::vector<uint8_t>(16, 0));
        EXPECT_FALSE(frames->Write(1, shown));
    }
}
