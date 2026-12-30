#include "client/features/mods/ModSceneRules.hpp"
#include "client/systems/particle/ParticleSystem.hpp"
#include "client/systems/renderer/DynamicLights.hpp"
#include "client/systems/renderer/gpu/mods/ModGpuHub.hpp"
#include "client/systems/renderer/gpu/mods/PackSubset.hpp"
#include "client/systems/renderer/gpu/passes/DynamicLightBound.hpp"

#include <gtest/gtest.h>

#include <set>

using namespace perlin;
namespace scene = perlin::mods::scene;

TEST(ModScene, EffectsFillInTheUsualValues) {
    const auto color = scene::EffectNamed("color");
    ASSERT_TRUE(color);
    const float brighter[] = {0.5f};
    const auto values = scene::EffectValues(*color, brighter);
    ASSERT_TRUE(values);
    EXPECT_EQ((*values)[0], 0.5f);
    EXPECT_EQ((*values)[1], 1.0f);
    EXPECT_EQ((*values)[3], 1.0f);
    EXPECT_FALSE(scene::EffectNamed("nothing"));
}

TEST(ModScene, EffectsRefuseBadValues) {
    const auto blur = *scene::EffectNamed("blur");
    const float tooMany[] = {1, 2}, negative[] = {-1}, none[] = {NAN};
    EXPECT_FALSE(scene::EffectValues(blur, tooMany));
    EXPECT_FALSE(scene::EffectValues(blur, negative));
    EXPECT_FALSE(scene::EffectValues(blur, none));
    for (size_t i = 0; i < scene::Effects().size(); ++i) {
        EXPECT_LE(scene::Effects()[i].params.size(), scene::kEffectParams);
        EXPECT_TRUE(scene::EffectValues(i, {})) << scene::Effects()[i].name;
    }
}

TEST(ModScene, FlickerStaysWithinItsStrength) {
    std::set<float> seen;
    for (int i = 0; i < 500; ++i) {
        const float factor = scene::FlickerFactor(0.4f, 7, i * 0.05);
        EXPECT_GE(factor, 0.6f - 1e-4f);
        EXPECT_LE(factor, 1.0f + 1e-4f);
        seen.insert(factor);
    }
    EXPECT_GT(seen.size(), 400u);
    EXPECT_EQ(scene::FlickerFactor(0, 7, 3), 1.0f);
}

TEST(ModScene, RayMeetsTheNearFaceOfABox) {
    const auto east = scene::HitBox({0, 0.5, 0.5}, {1, 0, 0}, {3, 0, 0}, {4, 1, 1});
    ASSERT_TRUE(east);
    EXPECT_DOUBLE_EQ(east->distance, 3);
    EXPECT_EQ(east->face, 4); // west
    const auto down = scene::HitBox({0.5, 5, 0.5}, {0, -1, 0}, {0, 0, 0}, {1, 0.9, 1});
    ASSERT_TRUE(down);
    EXPECT_NEAR(down->distance, 4.1, 1e-9);
    EXPECT_EQ(down->face, 1); // up
    EXPECT_FALSE(scene::HitBox({0, 5, 0.5}, {1, 0, 0}, {3, 0, 0}, {4, 1, 1}));
    EXPECT_FALSE(scene::HitBox({9, 0.5, 0.5}, {1, 0, 0}, {3, 0, 0}, {4, 1, 1}));
    EXPECT_DOUBLE_EQ(scene::HitBox({3.5, 0.5, 0.5}, {1, 0, 0}, {3, 0, 0}, {4, 1, 1})->distance, 0);
}

TEST(ModScene, WalkVisitsNeighboursUpToTheEnd) {
    std::vector<glm::ivec3> cells;
    const glm::dvec3 dir = glm::normalize(glm::dvec3(1, -2, 0.5));
    scene::WalkCells({-0.5, 0.5, 0.5}, dir, 100, [&](const glm::ivec3& cell) {
        cells.push_back(cell);
        return false;
    });
    EXPECT_EQ(cells.front(), glm::ivec3(-1, 0, 0));
    for (size_t i = 1; i < cells.size(); ++i) {
        const glm::ivec3 step = glm::abs(cells[i] - cells[i - 1]);
        EXPECT_EQ(step.x + step.y + step.z, 1);
    }
    const glm::ivec3 end(glm::floor(glm::dvec3(-0.5, 0.5, 0.5) + dir * 100.0));
    EXPECT_EQ(cells.back(), end);
}

TEST(ModScene, DecalIsCutToTheSquare) {
    const auto whole = scene::ClipToSquare({{-1, -1}, {2, -1}, {2, 2}, {-1, 2}});
    ASSERT_EQ(whole.size(), 4u);
    for (const auto& p : whole)
        EXPECT_TRUE((p.x == 0 || p.x == 1) && (p.y == 0 || p.y == 1));
    const auto half = scene::ClipToSquare({{0.5, -1}, {2, -1}, {2, 2}, {0.5, 2}});
    for (const auto& p : half)
        EXPECT_GE(p.x, 0.5);
    EXPECT_TRUE(scene::ClipToSquare({{2, 2}, {3, 2}, {3, 3}}).empty());
}

TEST(ModScene, DecalAxesLieInTheFace) {
    for (int face = 0; face < 6; ++face)
        for (const float turn : {0.0f, 30.0f, 90.0f}) {
            const auto axes = scene::AxesOf(face, turn);
            EXPECT_NEAR(glm::dot(axes.right, axes.out), 0, 1e-9);
            EXPECT_NEAR(glm::dot(axes.up, axes.out), 0, 1e-9);
            // Seen from outside, the picture is not mirrored.
            EXPECT_NEAR(glm::dot(glm::cross(axes.right, axes.up), axes.out), 1, 1e-9) << face;
        }
}

TEST(ModScene, WaypointFadesBeforeItsEnd) {
    EXPECT_EQ(scene::WaypointAlpha(1.0e6, 0), 1.0f);
    EXPECT_EQ(scene::WaypointAlpha(50, 100), 1.0f);
    EXPECT_NEAR(scene::WaypointAlpha(90, 100), 0.5f, 1e-5);
    EXPECT_EQ(scene::WaypointAlpha(101, 100), 0.0f);
}

TEST(ModScene, AtmosphereLeavesZeroesAlone) {
    perlin::abi::AtmosphereOverride look;
    look.skyTopColor = 0xFFFF0000;
    EXPECT_TRUE(scene::ValidAtmosphere(look));
    SkyFrame sky;
    sky.starBrightness = 0.25f;
    CloudDraw clouds;
    const float height = clouds.height;
    FogState fog;
    fog.environmentalEnd = 77;
    scene::StyleSky(look, sky, clouds);
    scene::StyleFog(look, fog);
    EXPECT_EQ(sky.skyColor[0], 1.0f);
    EXPECT_FALSE(sky.ownHorizon);
    EXPECT_EQ(sky.sunScale, 1.0f);
    EXPECT_EQ(sky.starBrightness, 0.25f);
    EXPECT_EQ(clouds.height, height);
    EXPECT_EQ(fog.environmentalEnd, 77);
    look.fogStart = 5;
    look.fogEnd = 4;
    EXPECT_FALSE(scene::ValidAtmosphere(look));
    look.fogEnd = NAN;
    EXPECT_FALSE(scene::ValidAtmosphere(look));
}

TEST(ModScene, LightFallsToNothingAtItsRadius) {
    dynlight::Light light;
    light.pos = {0, 0, 0};
    light.level = 15;
    light.radius = 30;
    light.color = {1, 0, 0};
    const std::vector lights{light};
    EXPECT_NEAR(dynlight::LevelAt(lights, {10, 0, 0}), 10, 1e-4);
    EXPECT_NEAR(dynlight::LevelAt(lights, {20, 0, 0}), 5, 1e-4);
    EXPECT_EQ(dynlight::LevelAt(lights, {31, 0, 0}), 0);
    EXPECT_EQ(dynlight::ColorAt(lights, {10, 0, 0}), glm::vec3(1, 0, 0));
    EXPECT_EQ(dynlight::ColorAt(lights, {40, 0, 0}), glm::vec3(1));
    // Only what the light adds is red.
    const auto tinted = dynlight::Tint({0.2f, 0.2f, 0.2f}, {1, 1, 1}, {1, 0, 0});
    EXPECT_NEAR(tinted.x, 1, 1e-6);
    EXPECT_NEAR(tinted.y, 0.2, 1e-6);
    // Blue is as strong as red, though the light of the game is warm. White keeps the warmth.
    EXPECT_NEAR(dynlight::Tint({}, {1, 0.8f, 0.4f}, {0, 0, 1}).z, 1, 1e-6);
    EXPECT_NEAR(dynlight::Tint({}, {1, 0.8f, 0.4f}, {1, 1, 1}).z, 0.4, 1e-6);
}

TEST(ModScene, AlignedLightFallsInStepsToItsRadius) {
    dynlight::Light light;
    light.pos = {0.5, 0.5, 0.5};
    light.level = 15;
    light.blockAligned = true;
    EXPECT_EQ(dynlight::LevelAt({light}, {2.1, 1.9, 0.2}), 12);
    light.radius = 30;
    EXPECT_EQ(dynlight::LevelAt({light}, {2.1, 1.9, 0.2}), 13);
    EXPECT_EQ(dynlight::LevelAt({light}, {20.5, 0.5, 0.5}), 5);
    EXPECT_EQ(dynlight::LevelAt({light}, {31.5, 0.5, 0.5}), 0);
}

TEST(ModScene, LightBoundCoversTheRadius) {
    const float lights[8][4] = {{10, 0, 0, 15}, {0, 0, 0, 15}};
    const float colors[8][4] = {{1, 1, 1, 0.5f}, {1, 1, 1, 1}};
    EXPECT_GE(gpu::DynamicLightRadiusSquared(lights, 2, colors), 40.0f * 40.0f);
    EXPECT_LT(gpu::DynamicLightRadiusSquared(lights, 2), 40.0f * 40.0f);
}

TEST(ModScene, BurstDecidesTheLookOfItsParticles) {
    using particle::ParticleSystem;
    EXPECT_FALSE(ParticleSystem::KindNamed("minecraft:nothing"));
    EXPECT_EQ(ParticleSystem::KindNamed("minecraft:large_smoke"), particle::Kind::LargeSmoke);
    ParticleSystem particles;
    ParticleSystem::Burst burst;
    burst.count = 20;
    burst.colour = {1, 0, 0, 0.5f};
    burst.lifetime = 7;
    particles.SpawnBurst(particle::Kind::Heart, burst);
    EXPECT_EQ(particles.Count(), 20u);
    std::vector<particle::Quad> quads;
    particles.Collect(0, {}, quads);
    ASSERT_EQ(quads.size(), 20u);
    for (const auto& quad : quads) {
        EXPECT_EQ(quad.abgr & 0xFFFFFF, 0x0000FFu);
        EXPECT_NEAR(static_cast<double>(quad.abgr >> 24), 127.5, 1.0);
    }
    for (int i = 0; i < 9; ++i)
        particles.Tick({}, {});
    EXPECT_EQ(particles.Count(), 0u);
}
