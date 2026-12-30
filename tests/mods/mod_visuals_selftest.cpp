#include "client/features/mods/ModVisuals.hpp"
#include "client/systems/entity/ItemTumble.hpp"
#include "client/systems/player/DamageEffect.hpp"

#include <gtest/gtest.h>
#include <limits>

namespace perlin::mods {
    using cull::TimePoint;
    constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

    TEST(ModVisuals, SomethingIsDrawnOnlyWhenNobodyTurnedItOff) {
        abi::RenderSwitches all, one, two;
        one.clouds = false;
        two.arrowsInPlayers = false;
        MergeSwitches(all, one);
        MergeSwitches(all, two);
        EXPECT_FALSE(all.clouds);
        EXPECT_FALSE(all.arrowsInPlayers);
        EXPECT_TRUE(all.sky);
    }

    TEST(ModVisuals, TheSmallestLimitWins) {
        abi::RenderLimits all, one, two;
        one.entityDistance = 40;
        two.entityDistance = 20;
        two.particles = 0;
        MergeLimits(all, one);
        MergeLimits(all, two);
        EXPECT_EQ(all.entityDistance, 20);
        EXPECT_EQ(all.particles, 0);
        EXPECT_LT(all.textureFps, 0) << "nobody asked for it";
        one.fireHeight = kNan;
        EXPECT_FALSE(ValidLimits(one));
        EXPECT_TRUE(ValidLimits(two));
    }

    TEST(ModVisuals, ParticleNamesDefaultsAndPlugins) {
        cull::Leases<ParticleFilter> filters;
        filters.Set("a", *ReadParticleFilter({{"flame"}, {{"*", 0.5f}, {"minecraft:heart", 2.0f}}}),
                    TimePoint::max());
        auto amounts = MergeParticles(filters);
        EXPECT_EQ(amounts.For("minecraft:flame"), 0);
        EXPECT_EQ(amounts.For("heart"), 2);
        EXPECT_EQ(amounts.For("my:own"), 0.5f);
        EXPECT_EQ(amounts.For(""), 0.5f);
        filters.Set("b", *ReadParticleFilter({{"my:own"}, {}}), TimePoint::max());
        amounts = MergeParticles(filters);
        EXPECT_EQ(amounts.For("my:own"), 0);
        EXPECT_EQ(amounts.For("heart"), 2);
        EXPECT_EQ(amounts.For("bubble"), 0.5f);
        EXPECT_FALSE(ReadParticleFilter({{""}, {}}));
        EXPECT_FALSE(ReadParticleFilter({{}, {{"heart", kNan}}}));
        EXPECT_FALSE(ReadParticleFilter({{}, {{"heart", -1.0f}}}));
        EXPECT_FALSE(ReadParticleFilter({{}, {{"heart", 17.0f}}}));
        EXPECT_FALSE(ParticleAmounts{}.Any());
    }

    TEST(ModVisuals, KindsOfTheClientFollowTheFilter) {
        const auto usual = particle::NormalRates();
        EXPECT_EQ(ScaleRates(usual, {}, true), usual);
        const auto less = ScaleRates(usual, {{{"minecraft:smoke", 0.0f}}, 0.5f}, true);
        EXPECT_EQ(less[static_cast<size_t>(particle::Kind::Smoke)], 0);
        EXPECT_EQ(less[static_cast<size_t>(particle::Kind::Flame)],
                  std::lround(static_cast<float>(usual[static_cast<size_t>(particle::Kind::Flame)]) * 0.5f));
        EXPECT_EQ(ScaleRates(usual, {}, false)[static_cast<size_t>(particle::Kind::Terrain)], 0);
    }

    TEST(ModVisuals, EffectsAreThinnedOutEvenly) {
        EffectCounter counter;
        int shown = 0;
        for (int i = 0; i < 100; ++i)
            shown += counter.Take("a", 0.25f);
        EXPECT_EQ(shown, 25);
        EXPECT_EQ(counter.Take("a", 1), 1);
        EXPECT_EQ(counter.Take("a", 0), 0);
        EXPECT_EQ(counter.Take("b", 3), 3);
    }

    TEST(ModVisuals, FogScales) {
        FogState fog;
        fog.environmentalStart = 10;
        fog.environmentalEnd = 100;
        fog.renderDistanceEnd = 200;
        FogState twice = fog, none = fog, same = fog;
        ScaleFog(twice, 2);
        EXPECT_FLOAT_EQ(twice.environmentalStart, 5);
        EXPECT_FLOAT_EQ(twice.environmentalEnd, 50);
        EXPECT_FLOAT_EQ(twice.renderDistanceEnd, 100);
        ScaleFog(none, 0);
        EXPECT_GE(none.environmentalEnd, kNoFog);
        ScaleFog(same, 1);
        EXPECT_EQ(same.environmentalEnd, 100);
    }

    TEST(ModVisuals, SkyFieldsAreChosenOneByOne) {
        abi::SkyStyle all, one, two;
        one.fields = abi::SkyField::Sky;
        one.sky = 0xFF0000;
        two.fields = abi::SkyFields(abi::SkyField::Sky) | abi::SkyField::CloudHeight;
        two.sky = 0x00FF00;
        two.cloudHeight = 90;
        MergeSky(all, one);
        MergeSky(all, two);
        SkyFrame sky;
        CloudDraw clouds;
        clouds.enabled = true;
        clouds.color[3] = 0.7f;
        sky.sunAngle = 1;
        StyleSky(all, sky);
        StyleClouds(all, clouds, 5);
        EXPECT_EQ(sky.skyColor[0], 1);
        EXPECT_EQ(sky.skyColor[1], 0);
        EXPECT_EQ(sky.sunAngle, 1) << "not chosen";
        EXPECT_EQ(clouds.height, 90);
        EXPECT_EQ(clouds.gameTicks, 0) << "not chosen";
        EXPECT_TRUE(clouds.enabled);
        two.fields = abi::SkyField::CloudOpacity;
        two.cloudOpacity = 0;
        StyleClouds(two, clouds, 0);
        EXPECT_FALSE(clouds.enabled);

        abi::SkyStyle bad;
        bad.sunSize = kNan;
        EXPECT_TRUE(ValidSky(bad)) << "the field is not chosen";
        bad.fields = abi::SkyField::SunSize;
        EXPECT_FALSE(ValidSky(bad));
        bad.fields = abi::SkyField::MoonPhase;
        EXPECT_FALSE(ValidSky(bad)) << "-1 is no phase";
    }

    TEST(ModVisuals, LightmapHasOneSize) {
        EXPECT_TRUE(ValidLightmap({}));
        EXPECT_TRUE(ValidLightmap(std::vector<uint8_t>(1024)));
        EXPECT_FALSE(ValidLightmap(std::vector<uint8_t>(1023)));
    }

    TEST(ModVisuals, TexturesRunAtAnotherRate) {
        TextureClock clock;
        EXPECT_EQ(clock.Advance(7, -1, 20), 7u);
        uint64_t steps = 0;
        for (int i = 0; i < 100; ++i)
            steps += clock.Advance(1, 5, 20);
        EXPECT_EQ(steps, 25u);
        EXPECT_EQ(clock.Advance(50, 0, 20), 0u);
    }

    TEST(ModVisuals, TerrainMaterials) {
        TerrainLook look;
        AddTints(look, {{"stone", 0xFF0000}, {"my:block", 0xFF808080}});
        AddTints(look, {{"minecraft:stone", 0x00FF00}});
        look.waterOpacity = 0;
        look.lavaOpacity = 0.5f;
        look.lava = {0, 0, 1};
        look.colors.grass = {{1, 0, 0}};
        const std::vector<std::string> names{"minecraft:air",   "minecraft:stone",        "my:block",
                                             "minecraft:water", "minecraft:flowing_lava", "minecraft:dirt"};
        BlockRemapTable table;
        table.map = {0, 1, 2, 3, 4, 5};
        ApplyTerrain(look, names, table);
        EXPECT_EQ(table.Material(1).tint, (std::array<float, 3>{0, 0, 0})) << "two plugins multiply";
        EXPECT_NEAR(table.Material(2).tint[0], 0.5f, 0.01f);
        EXPECT_EQ(table.map[3], 0) << "no water at all";
        EXPECT_EQ(table.map[4], 4);
        EXPECT_EQ(table.Material(4).opacity, 0.5f);
        EXPECT_EQ(table.Material(4).tint[2], 1);
        EXPECT_EQ(table.Material(5).tint, (std::array<float, 3>{1, 1, 1}));
        EXPECT_TRUE(table.colors.grass);

        BlockRemapTable plain;
        plain.map = {0, 1};
        ApplyTerrain({}, {"minecraft:air", "minecraft:stone"}, plain);
        EXPECT_TRUE(plain.materials.empty()) << "the fast path of the mesher stays";
    }

    TEST(ModVisuals, FogInsideALiquid) {
        FogState fog;
        fog.environmentalEnd = 30;
        auto custom = fog, clear = fog;
        abi::LiquidStyle style;
        StyleLiquidFog(style, custom);
        EXPECT_EQ(custom.environmentalEnd, 30) << "nothing chosen";
        style.customFog = true;
        style.fogColor = 0x00FF00;
        style.fogStart = 4;
        style.fogEnd = 9;
        StyleLiquidFog(style, custom);
        EXPECT_EQ(custom.environmentalStart, 4);
        EXPECT_EQ(custom.environmentalEnd, 9);
        EXPECT_EQ(custom.color.y, 1);
        style.clear = true;
        StyleLiquidFog(style, clear);
        EXPECT_GE(clear.environmentalEnd, kNoFog);
        style.opacity = kNan;
        EXPECT_FALSE(ValidLiquid(style));
    }

    TEST(ModVisuals, ColorGrade) {
        abi::ColorGrade grade;
        EXPECT_TRUE(ValidGrade(grade));
        FrameParams params{};
        params.timeSeconds = 2;
        params.bloom = 0.5f;
        grade.hue = 350;
        grade.hueSpeed = 50;
        grade.bloom = 0.2f;
        StyleGrade(grade, params);
        EXPECT_NEAR(params.modGrade.hue, glm::radians(90.0f), 1e-4f);
        EXPECT_EQ(params.modGrade.tint[1], 1);
        EXPECT_EQ(params.bloom, 0.5f) << "the player wants more";
        EXPECT_TRUE(params.modGrade.hand);
        grade.gamma = 0;
        EXPECT_FALSE(ValidGrade(grade));
        grade.gamma = 1;
        grade.includeUi = true;
        EXPECT_TRUE(ValidGrade(grade));
        grade.includeHand = false;
        EXPECT_FALSE(ValidGrade(grade));
    }

    TEST(ItemTumble, HopsAfterLandingAndComesToRest) {
        entity::ItemTumble item;
        EXPECT_EQ(item.hop(false, 0, 1), 0) << "it never fell";
        EXPECT_EQ(item.hop(true, 1, 1), 0);
        float highest = 0;
        for (double t = 2; t < 6; t += 0.01)
            highest = std::max(highest, item.hop(false, t, 1));
        EXPECT_NEAR(highest, 1, 0.01);
        EXPECT_EQ(item.hop(false, 6, 1), 0);
    }

    TEST(DamageEffect, ShakeIsAFactorOnTheTilt) {
        DamageEffect hurt;
        hurt.Hurt(0);
        hurt.Tick();
        const auto still = hurt.ViewMatrix(0, 100, 0), usual = hurt.ViewMatrix(0, 100);
        EXPECT_EQ(still, glm::mat4(1.0f));
        EXPECT_NE(usual, glm::mat4(1.0f));
        EXPECT_EQ(hurt.ViewMatrix(0, 100, 1), usual);
        EXPECT_GT(std::abs(hurt.ViewMatrix(0, 100, 2)[0][1]), std::abs(usual[0][1]));
    }
}
