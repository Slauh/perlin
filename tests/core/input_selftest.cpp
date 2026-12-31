#include "client/systems/bindings/KeyMapping.hpp"
#include "client/systems/gfx/Lightmap.hpp"
#include "client/systems/config/Options.hpp"
#include "client/systems/renderer/Environment.hpp"
#include "client/systems/renderer/Fog.hpp"

#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>

using namespace perlin;

namespace {
    TEST(Input, Bindings) {
        for (int key : std::initializer_list<int>{'A', 'Z', '0', '9', Key::Space, Key::Shift, Key::RightShift,
                                                  Key::Escape, Key::Up, Key::F1, Key::F5, Key::F12}) {
            const std::string name = KeyName(key);
            EXPECT_FALSE(name.empty());
            EXPECT_EQ(KeyFromName(name), key);
        }

        EXPECT_EQ(KeyName(Key::RightShift), "key.keyboard.right.shift");
        EXPECT_EQ(KeyFromName("key.keyboard.nonsense"), 0);
        EXPECT_EQ(KeyFromName("w"), 0);
        // Numeric key suffixes accept a leading number even when text follows it.
        EXPECT_EQ(KeyFromName("key.keyboard.f5suffix"), Key::F5);
        EXPECT_EQ(KeyFromName("key.keyboard.code.65suffix"), 'A');
        EXPECT_EQ(KeyFromName("key.keyboard.code.256"), 0);
        EXPECT_EQ(KeyFromName("key.keyboard.keypad.0suffix"), 0);
        EXPECT_EQ(MouseFromName("key.mouse.leftsuffix"), -1);
        EXPECT_EQ(MouseFromName(MouseName(Mouse::Right)), Mouse::Right);

        const KeyBindings defaults = DefaultBindings();
        EXPECT_EQ(defaults[static_cast<size_t>(Action::Emotes)], Binding::KeyboardKey('B'));
        EXPECT_EQ(std::string(ActionId(Action::Emotes)), "key.emotes");
        for (size_t i = 0; i < kActionCount; i++) {
            const Binding& b = defaults[i];
            EXPECT_NE(b.device, Binding::Device::None);
            EXPECT_EQ(Binding::Parse(b.Serialize()), b);
        }
        EXPECT_EQ(Binding::Parse("").device, Binding::Device::None);

        for (int code : {Pad::A, Pad::Y, Pad::Start, Pad::LeftStick, Pad::LeftTrigger, Pad::RightTrigger,
                         Pad::LeftStickUp, Pad::RightStickRight}) {
            const Binding b = Binding::PadButton(code);
            EXPECT_EQ(Binding::Parse(b.Serialize()), b);
        }
        EXPECT_EQ(Binding::Parse("pad.nonsense").device, Binding::Device::None);
        const KeyBindings pad = DefaultPadBindings();
        for (Action a : {Action::Forward, Action::Back, Action::Left, Action::Right, Action::Jump,
                         Action::Sneak, Action::Attack, Action::Use, Action::Pause})
            EXPECT_EQ(pad[static_cast<size_t>(a)].device, Binding::Device::Gamepad);
        const auto button = [&](Action action) {
            return pad[static_cast<size_t>(action)];
        };
        EXPECT_EQ(button(Action::SwapOffhand), Binding::PadButton(Pad::X));
        EXPECT_EQ(button(Action::Drop), Binding::PadButton(Pad::DpadDown));
        EXPECT_EQ(button(Action::Emotes), Binding::PadButton(Pad::DpadLeft));
        EXPECT_EQ(button(Action::CycleItemLeft), Binding::PadButton(Pad::LeftShoulder));
        EXPECT_EQ(button(Action::CycleItemRight), Binding::PadButton(Pad::RightShoulder));
    }

    TEST(Input, BetaVisualsAreScopedToWorld) {
        Options options;
        EXPECT_TRUE(options.useBetaVisuals);
        options.renderingStyle = "bedrock";
        options.bedrockAnimations = true;
        options.betaWorld = true;
        EXPECT_TRUE(options.BetaRendering() && options.BetaLighting() && options.BetaAnimations());
        EXPECT_FALSE(options.BedrockRendering() || options.BedrockLighting() || options.BedrockAnimations());
        options.useBetaVisuals = false;
        EXPECT_TRUE(options.BedrockRendering() && options.BedrockLighting() && options.BedrockAnimations());
        options.betaWorld = false;
        options.useBetaVisuals = true;
        EXPECT_FALSE(options.BetaRendering() || options.BetaLighting() || options.BetaAnimations());
        options.renderingStyle = "beta-1.7.3";
        EXPECT_TRUE(options.BetaLighting() && !options.BedrockLighting() && options.BetaRendering());
    }

    TEST(Input, ChosenAnimationsReplaceThoseOfBetaRendering) {
        using Style = Options::AnimationStyle;
        Options options;
        options.renderingStyle = "beta-1.7.3";
        EXPECT_EQ(options.ShownAnimations(), Style::Beta);
        for (const Style style : {Style::Java, Style::Bedrock, Style::Beta, Style::Java}) {
            options.ChooseAnimations(style);
            EXPECT_EQ(options.ShownAnimations(), style);
        }
        EXPECT_FALSE(options.BetaAnimations());

        Options modern;
        modern.ChooseAnimations(Style::Bedrock);
        EXPECT_TRUE(modern.BedrockAnimations());
        modern.renderingStyle = "beta-1.7.3";
        EXPECT_TRUE(modern.BetaAnimations()) << "Beta rendering still brings its animations";
    }

    TEST(Input, BetaLightmap) {
        uint8_t map[kLightmapBytes];
        BuildBetaLightmap(1.0f, false, 0.0f, map);
        EXPECT_EQ(map[0], 13);
        EXPECT_EQ(map[15 * 4], 255);
        for (int i = 0; i < kLightmapBytes; i += 4) {
            EXPECT_EQ(map[i], map[i + 1]);
            EXPECT_EQ(map[i], map[i + 2]);
            EXPECT_EQ(map[i + 3], 255);
        }
        BuildBetaLightmap(0.0f, false, 0.0f, map);
        EXPECT_LT(map[15 * 16 * 4], 255);
        EXPECT_EQ(map[15 * 4], 255);
    }

    TEST(Input, Lightmap) {
        LightmapParams day;
        day.skyFactor = 1.0f;
        day.skyLightColor = glm::vec3(1.0f);
        day.ambientColor = glm::vec3(10.0f / 255.0f);
        day.blockLightTint = glm::vec3(1.0f, 216.0f / 255.0f, 140.0f / 255.0f);
        uint8_t map[kLightmapBytes];
        BuildLightmap(day, map);
        auto texel = [&](int sky, int block) {
            return map + (sky * kLightmapSize + block) * 4;
        };
        EXPECT_EQ(texel(15, 0)[0], 255);
        EXPECT_EQ(texel(15, 0)[2], 255);
        EXPECT_EQ(texel(0, 0)[0], 24);
        EXPECT_LT(texel(0, 8)[2], texel(0, 8)[0]);
        for (int level = 0; level < 15; level++)
            EXPECT_LE(texel(level, 0)[1], texel(level + 1, 0)[1]);
        day.skyFactor = 0.24f;
        uint8_t dim[kLightmapBytes];
        BuildLightmap(day, dim);
        EXPECT_LT(dim[(15 * kLightmapSize) * 4 + 1], map[(15 * kLightmapSize) * 4 + 1]);
    }

    TEST(Input, UnchangingBiomeColorsRemainExactBetweenTicks) {
        EnvironmentInput input;
        input.ticks = 6000.0;
        input.biomeSkyColor = glm::vec3(0.47f, 0.61f, 0.91f);
        input.biomeFogColor = glm::vec3(0.81f, 0.84f, 0.89f);
        EnvironmentSampler sampler;
        const auto noon = sampler.Sample(input);
        for (int step = 1; step < 257; ++step) {
            input.ticks = 6000.0 + step / 257.0;
            const auto view = sampler.Sample(input);
            EXPECT_EQ(view.skyColor, noon.skyColor);
            EXPECT_EQ(view.fogColor, noon.fogColor);
        }
    }

    TEST(Input, EnvironmentAndFog) {
        const auto approxEqual = [](float a, float b, float tolerance = 1.0e-3f) {
            return std::fabs(a - b) <= tolerance;
        };
        const auto at = [](double ticks) {
            EnvironmentInput input;
            input.ticks = ticks;
            return SampleEnvironment(input);
        };
        const float pi = 3.14159265f;
        const auto angleNear = [&](float a, float b, float tolerance) {
            const float twoPi = 2.0f * pi;
            float d = std::fmod(std::fabs(a - b), twoPi);
            return std::min(d, twoPi - d) <= tolerance;
        };

        EXPECT_TRUE(angleNear(at(6000.5).sunAngle, 0.0f, 1.0e-3f));
        EXPECT_TRUE(angleNear(at(18000.0).sunAngle, pi, 5.0e-3f));
        EXPECT_TRUE(angleNear(at(6000.0).moonAngle, pi, 5.0e-3f));
        EXPECT_TRUE(approxEqual(at(6000.0).skyColor.z, 1.0f));
        EXPECT_TRUE(approxEqual(at(18000.0).skyColor.z, 0.0f));
        EXPECT_EQ(at(18000.0).starBrightness, 0.5f);
        EXPECT_EQ(at(6000.0).starBrightness, 0.0f);
        EXPECT_TRUE(approxEqual(at(6000.0).cloudColor.w, 0.8f));
        EXPECT_TRUE(approxEqual(at(18000.0).skyLightFactor, 0.24f));
        EXPECT_TRUE(approxEqual(at(6000.0).skyLightFactor, 1.0f));
        EXPECT_EQ(at(6000.0).sunriseColor.w, 0.0f);
        EXPECT_GT(at(12243.0).sunriseColor.w, 0.6f);
        EXPECT_EQ(at(30000.0).skyColor, at(6000.0).skyColor);
        EXPECT_EQ(at(-18000.0).skyColor, at(6000.0).skyColor);
        for (int day = 0; day < 16; day++)
            EXPECT_EQ(at(day * 24000.0 + 5000.0).moonPhase, day % 8);
        EnvironmentSampler sampler;
        for (double ticks : {6000.25, 6000.75, 6001.5, 6003.0, 6002.0, 12000.5, 12001.5}) {
            EnvironmentInput input;
            input.ticks = ticks;
            input.rain = ticks < 12000.0 ? 0.0f : 0.5f;
            const Environment kept = sampler.Sample(input), fresh = SampleEnvironment(input);
            EXPECT_EQ(kept.sunAngle, fresh.sunAngle);
            EXPECT_EQ(kept.skyColor, fresh.skyColor);
            EXPECT_EQ(kept.sunriseColor, fresh.sunriseColor);
        }
        EXPECT_EQ(EaseSunCurve(0.0f), 0.0f);
        EXPECT_TRUE(approxEqual(EaseSunCurve(1.0f), 1.0f));
        EXPECT_TRUE(approxEqual(EaseSunCurve(0.5f), 0.5f));
        EXPECT_TRUE(approxEqual(at(0.0).sunAngle, 2.0f * pi * EaseSunCurve(0.75f), 5.0e-3f));

        EnvironmentInput raining;
        raining.ticks = 6000.0;
        raining.rain = 1.0f;
        EXPECT_LT(SampleEnvironment(raining).skyColor.z, at(6000.0).skyColor.z);
        EXPECT_EQ(SampleEnvironment(raining).starBrightness, 0.0f);

        FogInput fogInput;
        fogInput.renderDistanceChunks = 8;
        const FogState fog = ComputeFog(at(6000.0), fogInput);
        EXPECT_TRUE(approxEqual(fog.renderDistanceEnd, 128.0f));
        EXPECT_TRUE(approxEqual(fog.renderDistanceStart, 115.2f));
        EXPECT_TRUE(approxEqual(fog.skyEnd, 128.0f));
        // Four times the render distance.
        EXPECT_TRUE(approxEqual(fog.cloudEnd, 512.0f));
        EXPECT_TRUE(approxEqual(fog.environmentalEnd, 1024.0f));
        EXPECT_EQ(fog.color.w, 1.0f);
        EXPECT_LT(ComputeFog(at(18000.0), fogInput).color.z, fog.color.z);
        fogInput.rain = 1.0f;
        fogInput.rainFogMultiplier = 1.0f;
        const Environment wet = SampleEnvironment(raining);
        const FogState wetFog = ComputeFog(wet, fogInput);
        EXPECT_TRUE(approxEqual(wetFog.environmentalStart, -160.0f));
        EXPECT_TRUE(approxEqual(wetFog.environmentalEnd, 768.0f));
        fogInput.rainFogMultiplier = 0.0f;
        EXPECT_TRUE(approxEqual(ComputeFog(wet, fogInput).environmentalStart, 0.0f));
        EXPECT_TRUE(approxEqual(ComputeFog(wet, fogInput).environmentalEnd, 1024.0f));
        fogInput.rain = 0.0f;
        EXPECT_EQ(ComputeFog(wet, fogInput).color, wetFog.color); // no double weather tint
        raining.dimension = Dimension::Nether;
        const auto netherWet = SampleEnvironment(raining);
        raining.rain = 0.0f;
        EXPECT_EQ(netherWet.fogColor, SampleEnvironment(raining).fogColor);
    }

    TEST(Environment, EffectsTakeTheSight) {
        const auto fogUnder = [](const EffectFog& effects) {
            FogState fog;
            fog.color = glm::vec4(0.8f, 0.6f, 0.4f, 1.0f);
            fog.environmentalEnd = 1024.0f;
            ApplyEffectFog(fog, effects, 128.0f);
            return fog;
        };
        EXPECT_FLOAT_EQ(fogUnder({}).environmentalEnd, 1024.0f);

        const FogState blind = fogUnder({.blindnessTicks = 200});
        EXPECT_FLOAT_EQ(blind.environmentalStart, 1.25f);
        EXPECT_FLOAT_EQ(blind.environmentalEnd, 5.0f);
        EXPECT_FLOAT_EQ(blind.skyEnd, 4.0f);
        EXPECT_EQ(blind.color, glm::vec4(0, 0, 0, 1));
        EXPECT_FLOAT_EQ(fogUnder({.blindnessTicks = -1}).environmentalEnd, 5.0f) << "endless blindness";
        const FogState ending = fogUnder({.blindnessTicks = 10});
        EXPECT_FLOAT_EQ(ending.environmentalEnd, 66.5f) << "the sight returns in the last second";
        EXPECT_FLOAT_EQ(ending.color.x, 0.2f);

        const FogState dark = fogUnder({.darkness = 1.0f});
        EXPECT_FLOAT_EQ(dark.environmentalStart, 11.25f);
        EXPECT_FLOAT_EQ(dark.environmentalEnd, 15.0f);
        EXPECT_FLOAT_EQ(fogUnder({.blindnessTicks = 200, .darkness = 1.0f}).environmentalEnd, 5.0f)
            << "blindness hides more than darkness";

        EXPECT_FLOAT_EQ(DarknessPulse(1.0f, 0.0), 0.45f);
        EXPECT_FLOAT_EQ(DarknessPulse(1.0f, 40.0), 0.0f) << "the light comes back between two beats";
        EXPECT_FLOAT_EQ(DarknessPulse(0.5f, 80.0), 0.225f);
    }
}
