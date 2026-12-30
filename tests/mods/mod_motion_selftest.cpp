#include "client/features/mods/ModMotionRules.hpp"
#include "client/systems/audio/AudioEngine.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <memory>
#include <numbers>
#include <vector>

using namespace perlin;

namespace {
    constexpr int kRate = 48000;

    audio::PcmPtr Tone(float hertz, float seconds) {
        auto pcm = std::make_shared<audio::Pcm>();
        pcm->rate = kRate;
        pcm->samples.resize(static_cast<size_t>(seconds * kRate));
        for (size_t i = 0; i < pcm->samples.size(); ++i)
            pcm->samples[i] = static_cast<int16_t>(
                std::sin(2.0 * std::numbers::pi * hertz * static_cast<double>(i) / kRate) * 12000.0);
        return pcm;
    }

    // What a tone in one category sounds like.
    std::vector<float> Mixed(const audio::PcmPtr& pcm, audio::Category category,
                             const std::vector<std::pair<audio::Category, audio::DspSettings>>& effects,
                             int frames = kRate) {
        audio::AudioEngine engine;
        for (const auto& [on, settings] : effects)
            engine.SetDsp(on, settings);
        audio::Voice voice;
        voice.pcm = pcm;
        voice.category = category;
        engine.Start(voice);
        std::vector<float> out(static_cast<size_t>(frames) * 2);
        for (int at = 0; at < frames; at += 480)
            engine.Mix(out.data() + at * 2, std::min(480, frames - at));
        return out;
    }

    float Loudness(const std::vector<float>& stereo, double from, double to) {
        const auto first = static_cast<size_t>(from * kRate), last = static_cast<size_t>(to * kRate);
        double sum = 0;
        for (size_t i = first; i < last; ++i)
            sum += static_cast<double>(stereo[i * 2]) * stereo[i * 2];
        return static_cast<float>(std::sqrt(sum / static_cast<double>(last - first)));
    }

    // How strong one frequency is.
    double Strength(const std::vector<float>& stereo, double hertz, double from, double to) {
        const auto first = static_cast<size_t>(from * kRate), last = static_cast<size_t>(to * kRate);
        double real = 0, imaginary = 0;
        for (size_t i = first; i < last; ++i) {
            const double turn = 2.0 * std::numbers::pi * hertz * static_cast<double>(i) / kRate;
            real += stereo[i * 2] * std::cos(turn);
            imaginary += stereo[i * 2] * std::sin(turn);
        }
        return std::hypot(real, imaginary) / static_cast<double>(last - first);
    }

    using audio::Category;
    using audio::DspSettings;
}

TEST(ModMotion, PathFollowsItsKeyframes) {
    using mods::PathFrame;
    const std::vector<PathFrame> path = {{.seconds = 1, .position = {0, 10, 0}, .yaw = 170},
                                         {.seconds = 3, .position = {4, 10, 0}, .yaw = -170, .fov = 30},
                                         {.seconds = 5, .position = {4, 20, 0}, .yaw = -170, .fov = 30}};
    const auto start = mods::PathAt(path, 0, false, 70);
    ASSERT_TRUE(start);
    EXPECT_EQ(start->position.x, 0);
    EXPECT_EQ(start->fov, 0);
    const auto middle = mods::PathAt(path, 2, false, 70);
    ASSERT_TRUE(middle);
    EXPECT_NEAR(middle->position.x, 2, 1e-5);
    EXPECT_NEAR(middle->yaw, 180, 1e-3); // the short way
    EXPECT_NEAR(middle->fov, 50, 1e-3);  // from the view of the player
    EXPECT_NEAR(mods::PathAt(path, 5, false, 70)->position.y, 20, 1e-5);
    EXPECT_FALSE(mods::PathAt(path, 5.01, false, 70));
    EXPECT_NEAR(mods::PathAt(path, 7, true, 70)->position.x, 2, 1e-5);
}

TEST(ModMotion, PathBearsOddKeyframes) {
    using mods::PathFrame;
    EXPECT_FALSE(mods::PathAt({}, 0, true, 70));
    // One frame that repeats holds the camera; two at the same time are a cut.
    EXPECT_TRUE(mods::PathAt({{.seconds = 0}}, 100, true, 70));
    const std::vector<PathFrame> cut = {{.seconds = 0, .position = {1, 0, 0}},
                                        {.seconds = 1, .position = {1, 0, 0}},
                                        {.seconds = 1, .position = {9, 0, 0}},
                                        {.seconds = 2, .position = {9, 0, 0}}};
    EXPECT_EQ(mods::PathAt(cut, 0.999, false, 70)->position.x, 1);
    EXPECT_EQ(mods::PathAt(cut, 1, false, 70)->position.x, 9);
}

TEST(ModMotion, EasingNames) {
    EXPECT_EQ(mods::EaseNamed(""), 0);
    EXPECT_EQ(mods::EaseNamed("linear"), 0);
    EXPECT_EQ(mods::EaseNamed("in_out_sine"), 16);
    EXPECT_EQ(mods::EaseNamed("ease_in"), mods::EaseNamed("in_quad"));
    EXPECT_FALSE(mods::EaseNamed("wobble"));
    const std::vector<mods::PathFrame> eased = {{.seconds = 0, .ease = 2},
                                                {.seconds = 1, .position = {1, 0, 0}}};
    EXPECT_NEAR(mods::PathAt(eased, 0.5, false, 70)->position.x, 0.25, 1e-5);
}

TEST(ModMotion, ShakeDiesAway) {
    float early = 0, late = 0;
    for (int i = 0; i < 100; ++i) {
        early = std::max(early, glm::length(mods::ShakeAt(5, i * 0.002, 1, 10)));
        late = std::max(late, glm::length(mods::ShakeAt(5, 0.8 + i * 0.002, 1, 10)));
    }
    EXPECT_GT(early, 2);
    EXPECT_LT(early, 10);
    EXPECT_LT(late, early * 0.1f);
    EXPECT_EQ(mods::ShakeAt(5, 1, 1, 10), glm::vec3(0.0f));
}

TEST(ModMotion, DspLeavesOtherSoundsAlone) {
    const auto tone = Tone(440, 1);
    const auto plain = Mixed(tone, Category::Music, {});
    EXPECT_GT(Loudness(plain, 0.1, 0.9), 0.05f);
    // An effect on silence adds nothing that can be heard.
    const auto beside = Mixed(tone, Category::Music, {{Category::Block, {.lowpassHz = 100}}});
    for (size_t i = 0; i < plain.size(); ++i)
        ASSERT_NEAR(beside[i], plain[i], 1e-9f);
    // Nothing set changes nothing.
    EXPECT_EQ(Mixed(tone, Category::Music, {{Category::Music, {}}}), plain);
    audio::AudioEngine engine;
    engine.SetDsp(Category::Music, DspSettings{.lowpassHz = 100});
    engine.SetDsp(Category::Music, std::nullopt);
    audio::Voice voice;
    voice.pcm = tone;
    voice.category = Category::Music;
    engine.Start(voice);
    std::vector<float> after(960);
    engine.Mix(after.data(), 480);
    EXPECT_TRUE(std::equal(after.begin(), after.end(), plain.begin()));
}

TEST(ModMotion, DspFilters) {
    const auto low = Tone(200, 1), high = Tone(6000, 1);
    const auto left = [&](const audio::PcmPtr& tone, DspSettings settings, Category on = Category::Music) {
        return Loudness(Mixed(tone, Category::Music, {{on, settings}}), 0.2, 0.8) /
               Loudness(Mixed(tone, Category::Music, {}), 0.2, 0.8);
    };
    EXPECT_LT(left(high, {.lowpassHz = 800}), 0.05f);
    EXPECT_GT(left(low, {.lowpassHz = 800}), 0.95f);
    EXPECT_LT(left(low, {.highpassHz = 2000}), 0.05f);
    EXPECT_GT(left(high, {.highpassHz = 2000}), 0.95f);
    // The master bus carries every category.
    EXPECT_LT(left(high, {.lowpassHz = 800}, Category::Master), 0.05f);
}

TEST(ModMotion, DspTailsGoOnAndEnd) {
    const auto click = Tone(500, 0.05f);
    EXPECT_EQ(Loudness(Mixed(click, Category::Block, {}), 0.2, 0.9), 0);
    const auto echo =
        Mixed(click, Category::Block, {{Category::Block, {.echoMs = 300, .echoFeedback = 0.5f}}});
    EXPECT_LT(Loudness(echo, 0.1, 0.28), 1e-4f);
    const float first = Loudness(echo, 0.3, 0.35), second = Loudness(echo, 0.6, 0.65);
    EXPECT_NEAR(first / Loudness(echo, 0, 0.05), 0.5f, 0.05f);
    EXPECT_NEAR(second / first, 0.5f, 0.05f);
    const auto room = Mixed(click, Category::Block,
                            {{Category::Block, {.reverbWet = 0.5f, .reverbSeconds = 0.5f}}}, kRate * 2);
    EXPECT_GT(Loudness(room, 0.1, 0.2), 1e-3f);
    EXPECT_LT(Loudness(room, 1.5, 1.9), 1e-4f);
}

TEST(ModMotion, DspShiftsPitch) {
    const auto shifted = Mixed(Tone(440, 1), Category::Music, {{Category::Music, {.pitch = 1.5f}}});
    // The readers fade in and out, so the tone spreads a little around its new place.
    double near660 = 0;
    for (double hertz = 640; hertz <= 680; hertz += 1)
        near660 = std::max(near660, Strength(shifted, hertz, 0.2, 0.9));
    EXPECT_GT(near660, 5 * Strength(shifted, 440, 0.2, 0.9));
    EXPECT_GT(Loudness(shifted, 0.2, 0.9), 0.05f);
}
