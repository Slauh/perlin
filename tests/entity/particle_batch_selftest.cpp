// Batched particle expressions must match the per-particle scope path exactly.
// The reference definition is identical except for a random call that adds
// nothing to the result but disables batching for that definition.
#include "../support/TempDirectory.hpp"
#include "client/systems/gfx/Frustum.hpp"
#include "client/systems/particle/DataParticles.hpp"

#include <gtest/gtest.h>
#include "render/UiPrimitives.hpp"
#include <algorithm>
#include <bit>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

    std::string Effect(const std::string& id, const std::string& suffix) {
        // `suffix` multiplies selected expressions by exactly one.
        std::string text = R"json({
  "format_version": "1.10.0",
  "particle_effect": {
    "description": {"identifier": "@ID@",
      "basic_render_parameters": {"material": "particles_blend", "texture": "textures/particle/test"}},
    "curves": {
      "variable.fade": {"type": "catmull_rom", "input": "variable.particle_age", "horizontal_range": "variable.particle_lifetime", "nodes": [0, 1.0, 0.5, 0.0, 0]},
      "variable.pulse": {"type": "linear", "input": "variable.fade * 2", "nodes": [0.2, 1.0, 0.3]}
    },
    "components": {
      "minecraft:emitter_initialization": {"creation_expression": "variable.spread = 1.5 + variable.emitter_random_1;"},
      "minecraft:emitter_rate_instant": {"num_particles": 300},
      "minecraft:emitter_lifetime_once": {"active_time": 2},
      "minecraft:emitter_shape_sphere": {"radius": 0.5, "direction": "outwards"},
      "minecraft:particle_lifetime_expression": {"max_lifetime": "1 + variable.particle_random_1"},
      "minecraft:particle_initial_speed": 2,
      "minecraft:particle_motion_dynamic": {
        "linear_acceleration": ["math.sin(variable.particle_age * 360) * variable.spread", "-4 * variable.pulse@SUFFIX@", "variable.particle_random_2 - 0.5"],
        "linear_drag_coefficient": "0.5 + variable.fade * 0.25", "rotation_acceleration": "variable.particle_random_3 * 90"},
      "minecraft:particle_appearance_billboard": {
        "size": ["0.1 + variable.pulse * 0.2 * variable.spread", "math.clamp(variable.particle_age, 0, 0.3) + 0.05@SUFFIX@"],
        "facing_camera_mode": "rotate_xyz",
        "uv": {"texture_width": 128, "texture_height": 128, "uv": ["math.floor(variable.particle_random_4 * 8) * 8", 0], "uv_size": [8, 8]}},
      "minecraft:particle_appearance_tinting": {"color": ["variable.fade", "variable.pulse", "1 - variable.fade", "math.min(1, variable.particle_lifetime - variable.particle_age)"]}
    }
  }
})json";
        const auto replace = [&](const std::string& key, const std::string& value) {
            for (size_t at; (at = text.find(key)) != std::string::npos;)
                text.replace(at, key.size(), value);
        };
        replace("@ID@", id);
        replace("@SUFFIX@", suffix);
        return text;
    }

    bool SameQuad(const perlin::particle::CustomQuad& a, const perlin::particle::CustomQuad& b) {
        const auto f = [](float x) {
            return std::bit_cast<uint32_t>(x);
        };
        return a.texture == b.texture && a.blend == b.blend && a.blockLight == b.blockLight &&
               a.skyLight == b.skyLight && a.centre == b.centre && a.abgr == b.abgr && f(a.u0) == f(b.u0) &&
               f(a.v0) == f(b.v0) && f(a.u1) == f(b.u1) && f(a.v1) == f(b.v1) &&
               f(a.right.x) == f(b.right.x) && f(a.right.y) == f(b.right.y) && f(a.right.z) == f(b.right.z) &&
               f(a.up.x) == f(b.up.x) && f(a.up.y) == f(b.up.y) && f(a.up.z) == f(b.up.z);
    }
}

TEST(ParticleBatch, MatchesTheReference) {
    const perlin::test::TempDirectory temporary;
    const auto& root = temporary.Path();
    fs::create_directories(root / "particles");
    std::ofstream(root / "particles" / "batched.json") << Effect("test:batched", "");
    std::ofstream(root / "particles" / "reference.json")
        << Effect("test:reference", " * (1 + math.random(0, 0))");
    perlin::particle::DataParticles batched, reference;
    batched.ConfigureNow({root.string()});
    reference.ConfigureNow({root.string()});
    EXPECT_TRUE(batched.Has("test:batched")) << "definitions load";
    EXPECT_TRUE(reference.Has("test:reference"));
    perlin::particle::DataWorld world;
    perlin::particle::CameraView view;
    for (int emitter = 0; emitter < 4; ++emitter) {
        const glm::dvec3 at(emitter * 3.0, 70, 0);
        EXPECT_TRUE(batched.Spawn("test:batched", at, R"({"variable.extra": 2})"));
        EXPECT_TRUE(reference.Spawn("test:reference", at, R"({"variable.extra": 2})"));
    }
    std::vector<perlin::particle::CustomQuad> a;
    for (int frame = 0; frame < 90; ++frame) {
        batched.Update(1.0f / 60, world);
        std::vector<perlin::particle::CustomQuad> b;
        batched.Collect(view, world, a, perlin::particle::DataParticles::Output::Replace);
        reference.Update(1.0f / 60, world);
        reference.Collect(view, world, b);
        EXPECT_EQ(batched.Count(), reference.Count()) << "frame " << frame;
        ASSERT_EQ(a.size(), b.size()) << "frame " << frame;
        for (size_t i = 0; i < a.size(); ++i)
            ASSERT_TRUE(SameQuad(a[i], b[i])) << "quad " << i << " differs at frame " << frame;
    }
    EXPECT_GT(batched.Count(), 500) << "particles alive during the comparison";
}

TEST(ParticleBatch, InstanceSizeAndCpuFallbackAgree) {
    const perlin::test::TempDirectory temp;
    const auto dir = temp.Path() / "particles";
    fs::create_directories(dir);
    std::ofstream(dir / "linear.json") << R"json({
        "format_version":"1.10.0",
        "particle_effect":{
            "description":{"identifier":"test:linear","basic_render_parameters":{
                "material":"particles_blend","texture":"textures/particle/test"}},
            "components":{
                "minecraft:emitter_rate_instant":{"num_particles":71},
                "minecraft:emitter_lifetime_once":{"active_time":2},
                "minecraft:particle_lifetime_expression":{"max_lifetime":3},
                "minecraft:particle_appearance_billboard":{
                    "size":["0.05 + v.particle_random_1*0.05","0.05 + v.particle_random_1*0.05"],
                    "facing_camera_mode":"rotate_xyz"}
            }
        }
    })json";
    using namespace perlin::particle;
    DataParticles particles;
    particles.ConfigureNow({temp.Path().string()});
    ASSERT_TRUE(particles.Spawn("test:linear", {0, 0, 0}));
    DataWorld world;
    particles.Update(1.f / 60, world);
    CameraView view;
    std::vector<CustomQuad> normal, packed;
    particles.Collect(view, world, normal);
    view.instanceBasis = true;
    particles.Collect(view, world, packed);
    ASSERT_EQ(normal.size(), 71u);
    ASSERT_EQ(packed.size(), normal.size());
    for (size_t i = 0; i < packed.size(); ++i) {
        const auto& q = packed[i];
        ASSERT_EQ(q.drawScale.y, 0.05f);
        perlin::ParticleInstance geometry{};
        for (int k = 0; k < 3; ++k) {
            geometry.positions[0][k] = static_cast<float>(q.centre[k]);
            geometry.positions[1][k] = q.right[k];
            geometry.positions[2][k] = q.up[k];
            geometry.positions[3][k] = q.drawScale[k];
        }
        for (unsigned j = 0; j < 4; ++j) {
            const auto& ref = normal[i];
            const auto side = glm::vec3(ref.centre) + ((j == 1 || j == 2) ? ref.right : -ref.right);
            const auto expected = j < 2 ? side - ref.up : side + ref.up;
            float actual[3];
            geometry.ExpandCorner(j, actual);
            float expanded[4][3];
            geometry.ExpandCorners(expanded);
            for (int k = 0; k < 3; ++k)
                EXPECT_EQ(expanded[j][k], actual[k]);
            for (int k = 0; k < 3; ++k)
                EXPECT_EQ(actual[k], expected[k]);
        }
    }
}

TEST(ParticleBatch, DirectBatchesMatchOrderedQuadsAcrossMaterialsAndViews) {
    using namespace perlin::particle;
    const perlin::test::TempDirectory temp;
    const auto dir = temp.Path() / "particles";
    fs::create_directories(dir);
    std::ofstream(dir / "curve.json") << Effect("test:curve", "");
    const auto write = [&](const char* id, const char* texture) {
        std::ofstream(dir / (std::string(id) + ".json"))
            << R"({"particle_effect":{"description":{"identifier":"test:)" << id
            << R"(","basic_render_parameters":{"material":"particles_add","texture":")" << texture
            << R"("}},"components":{
              "minecraft:emitter_rate_instant":{"num_particles":8},
              "minecraft:particle_appearance_billboard":{
                "size":["0.05 + v.particle_random_1*0.05","0.05 + v.particle_random_1*0.05"],
                "uv":{"texture_width":64,"texture_height":32,"flipbook":{
                  "base_UV":[1,2],"size_UV":[8,6],"step_UV":[8,0],"max_frame":6,"frames_per_second":20}}},
              "minecraft:particle_appearance_tinting":{"color":[0.25,0.5,0.75,0.4]}}}})";
    };
    write("add", "textures/particle/test");
    write("other", "textures/particle/other");
    DataParticles particles;
    particles.ConfigureNow({temp.Path().string()});
    const glm::dvec3 base(16777216, 64, -16777216);
    int emitter = 0;
    for (const char* id : {"test:add", "test:add", "test:curve", "test:other", "test:add"})
        ASSERT_TRUE(particles.Spawn(id, base + glm::dvec3(++emitter + 0.125, 0.25, -0.5)));
    DataWorld world;
    particles.Update(0.075f, world);
    CameraView view;
    view.right = {0, 0, -1};
    using Key = std::pair<std::string, int>;
    std::map<Key, std::vector<perlin::ParticleQuadInstance>> batches;
    int lookups = 0;
    const auto batchFor = [&](const std::string& texture, int blend) -> auto& {
        ++lookups;
        return batches[{texture, blend}];
    };
    for (bool levels : {false, true}) {
        world.light = [](const glm::dvec3&) {
            return glm::vec3(0.25f, 0.75f, 1);
        };
        if (levels)
            world.lightLevels = [](const glm::dvec3&) {
                return glm::ivec2(6, 12);
            };
        std::vector<CustomQuad> reference;
        view.instanceBasis = true;
        particles.Collect(view, world, reference);
        view.instanceBasis = false;
        lookups = 0;
        batches.clear();
        particles.CollectInstances(view, world, base, batchFor);
        EXPECT_EQ(lookups, 4);
        ASSERT_EQ(batches.size(), 3u);
        ASSERT_EQ(reference.size(), 332u);
        std::map<Key, size_t> offsets;
        for (const auto& q : reference) {
            const Key key{q.texture, q.blend};
            const auto& batch = batches.at(key);
            const size_t row = offsets[key]++;
            ASSERT_LT(row, batch.size());
            const auto& instance = batch[row];
            const auto& g = instance.geometry;
            const glm::vec3 centre(q.centre - base);
            for (int k = 0; k < 3; ++k) {
                EXPECT_EQ(g.positions[0][k], centre[k]);
                EXPECT_EQ(g.positions[1][k], q.right[k]);
                EXPECT_EQ(g.positions[2][k], q.up[k]);
                EXPECT_EQ(g.positions[3][k], q.drawScale[k]);
            }
            EXPECT_EQ(g.uv[0], q.u0);
            EXPECT_EQ(g.uv[1], q.v0);
            EXPECT_EQ(g.uv[2], q.u1);
            EXPECT_EQ(g.uv[3], q.v1);
            EXPECT_EQ(g.abgr, q.abgr);
            EXPECT_EQ(instance.blockLight, q.blockLight);
            EXPECT_EQ(instance.skyLight, q.skyLight);
        }
        for (const auto& [key, batch] : batches)
            EXPECT_EQ(batch.size(), offsets[key]);
    }
    perlin::Frustum outside{};
    outside.planes[0][1] = 1;
    outside.planes[0][3] = -10000;
    outside.Refresh();
    view.frustum = &outside;
    lookups = 0;
    particles.CollectInstances(view, world, base, batchFor);
    EXPECT_EQ(lookups, 0);
    EXPECT_EQ(particles.Count(), 332u);
}

TEST(ParticleBatch, CollisionExpressionAndParametricAngle) {
    using namespace perlin::particle;
    const perlin::test::TempDirectory temp;
    const auto dir = temp.Path() / "particles";
    fs::create_directories(dir);
    for (bool rotate : {false, true}) {
        auto text = Effect(rotate ? "test:angle" : "test:collision", "");
        text.insert(text.find("\"minecraft:particle_motion_dynamic\""),
                    rotate ? R"("minecraft:particle_motion_parametric":{"rotation":"90 + v.particle_age"},)"
                           : R"("minecraft:particle_motion_collision":{"enabled":"v.particle_age > 0.01"},)");
        std::ofstream(dir / (rotate ? "angle.json" : "collision.json")) << text;
    }
    DataParticles particles;
    particles.ConfigureNow({temp.Path().string()});
    DataWorld world;
    int probes = 0;
    world.solid = [&](int, int, int) {
        ++probes;
        return false;
    };
    ASSERT_TRUE(particles.Spawn("test:collision", {0, 0, 0}));
    particles.Update(.05f, world);
    EXPECT_EQ(probes, 0);
    particles.Update(.05f, world);
    EXPECT_GT(probes, 0);
    particles.Clear();
    ASSERT_TRUE(particles.Spawn("test:angle", {0, 0, 0}));
    particles.Update(.05f, world);
    std::vector<CustomQuad> quads;
    particles.Collect(CameraView{}, world, quads);
    ASSERT_FALSE(quads.empty());
    EXPECT_NEAR(quads.front().right.x, 0, 1e-5);
    EXPECT_GT(std::abs(quads.front().right.y), .001f);
}
