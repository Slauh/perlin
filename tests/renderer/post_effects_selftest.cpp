#include "client/systems/renderer/gpu/passes/PostEffectPlan.hpp"

#include "client/systems/renderer/gpu/passes/BlurMaskPolicy.hpp"
#include "client/systems/renderer/gpu/passes/VelocityRegion.hpp"
#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <random>

using namespace perlin::gpu;

namespace {
    static_assert(upscale_shader::SpatialMode(1) == 0.0f);
    static_assert(upscale_shader::SpatialMode(2) == 1.0f);
    static_assert(upscale_shader::SpatialMode(3) == 1.0f);
    static_assert(upscale_shader::SpatialMode(4) == 3.0f);
    static_assert(upscale_shader::SpatialMode(-1) == 1.0f);
    static_assert(upscale_shader::kSharpen == 2.0f);

    // Pin the persisted IDs independently of the production filter constants.
    constexpr int temporalFilter = 3;
    constexpr int bilinearFilter = 4;

    float RefHalton(uint32_t index, uint32_t base) {
        float fraction = 1.0f, result = 0.0f;
        while (index > 0) {
            fraction /= static_cast<float>(base);
            result += fraction * static_cast<float>(index % base);
            index /= base;
        }
        return result;
    }

    PostEffects Reference(const PostEffectInputs& in) {
        PostEffects plan;
        const float scale = in.disableUpscale ? 1.0f : std::clamp(in.renderScale, 0.25f, 1.0f);
        plan.scaled = scale < 0.999f;
        plan.w = plan.scaled
                     ? std::max(32, static_cast<int>(std::lround(static_cast<float>(in.width) * scale)))
                     : in.width;
        plan.h = plan.scaled
                     ? std::max(32, static_cast<int>(std::lround(static_cast<float>(in.height) * scale)))
                     : in.height;
        plan.temporal = !in.disableUpscale && in.upscaler == temporalFilter && in.hasTemporalProgram;
        plan.bloom = in.bloom > 0.001f && !in.disableBloom && in.hasBloomProgram;
        plan.blur = (in.motionBlur > 0.001f || in.menuBlur > 0.01f) && !in.disableBlur && in.hasPostProgram;
        plan.sceneCopy = in.packSceneCopyWanted && !in.disableSsr && !in.packRunning;
        plan.active = !in.postFailed &&
                      (plan.blur || plan.sceneCopy || plan.bloom || plan.scaled || plan.temporal ||
                       in.modEffect || (in.antiAliasing > 0 && !in.packRunning)) &&
                      in.hasPostProgram;
        if (in.javaActive && !in.postFailed && in.hasPostProgram)
            plan.active = true;
        if (in.javaChainReady) {
            plan.scaled = plan.bloom = plan.blur = false;
            plan.sceneCopy = true;
            plan.w = in.width;
            plan.h = in.height;
        }
        return plan;
    }

    bool Same(const PostEffects& a, const PostEffects& b) {
        return a.active == b.active && a.scaled == b.scaled && a.temporal == b.temporal &&
               a.bloom == b.bloom && a.blur == b.blur && a.sceneCopy == b.sceneCopy && a.w == b.w &&
               a.h == b.h;
    }

    TEST(PostEffects, MovingVelocityRegion) {
        unsigned cells[6 * 4] = {};
        VelocityRegion old{0, 0, 2, 2};
        cells[0] = cells[7] = 5;
        cells[8] = 42;
        old.Clear(cells, 6);
        EXPECT_EQ(cells[0], 0u);
        EXPECT_EQ(cells[7], 0u);
        EXPECT_EQ(cells[8], 42u);
        VelocityRegion dirty{6, 4, 0, 0};
        dirty.Include({4, 1, 6, 4});
        dirty.Include(old);
        EXPECT_EQ(dirty.left, 0);
        EXPECT_EQ(dirty.top, 0);
        EXPECT_EQ(dirty.right, 6);
        EXPECT_EQ(dirty.bottom, 4);
    }

    TEST(PostEffects, BlurMaskSchedule) {
        BlurMaskPolicy policy;
        uint8_t pixels[2 * 64] = {};
        // Padding and direction-specific flags must not count as full coverage.
        for (unsigned i = 0; i < 128; ++i)
            pixels[i] = (i % 64 >= 40 || i % 4 != 0) ? 255 : 0;
        EXPECT_TRUE(policy.UseMask(0));
        EXPECT_TRUE(policy.Probe(0));
        policy.Issued(0);
        EXPECT_FALSE(policy.Ready(2, 3));
        EXPECT_TRUE(policy.Ready(3, 3));
        policy.Observe(pixels, 64, 10, 2);
        EXPECT_FALSE(policy.UseMask(23));
        EXPECT_TRUE(policy.UseMask(24));
        policy.Issued(24);
        EXPECT_FALSE(policy.UseMask(25));
        EXPECT_FALSE(policy.Probe(48));
        for (unsigned i = 0; i < 5; ++i)
            pixels[4 * i] = 255;
        policy.Observe(pixels, 64, 10, 2);
        EXPECT_FALSE(policy.UseMask(27));
        policy.Issued(48);
        pixels[20] = 255;
        policy.Observe(pixels, 64, 10, 2);
        EXPECT_TRUE(policy.UseMask(51));
        policy.Issued(72);
        pixels[20] = 0;
        policy.Observe(pixels, 64, 10, 2);
        EXPECT_TRUE(policy.UseMask(75));
        policy.Issued(96);
        policy.Observe(nullptr, 64, 10, 2);
        EXPECT_FALSE(policy.pending);
        EXPECT_TRUE(policy.UseMask(99));
    }

    TEST(PostEffects, MotionBlurDepthMaskMargins) {
        // Keep synchronized with the shutter curve and the 16 px tile reduction.
        constexpr float reach = 24.0f * (1.0f + 0.24f);
        static_assert(reach + 1.0f < 2 * 16);
        // Allow one half-precision ULP of error at each normal endpoint.
        constexpr float error = 1.0f / 1024.0f;
        constexpr float minimumRatio = 0.928f * (1.0f - error) / (1.0f + error);
        static_assert(1.0f - minimumRatio < 0.075f);
        static_assert(0.0001f * (1.0f - error) > 1.0f / 16384.0f);
    }

    TEST(PostEffects, MotionShutterTracksRealTimeAcrossRefreshRates) {
        for (int fps : {30, 60, 120, 240, 480}) {
            const double interval = 1.0 / fps;
            EXPECT_NEAR(MotionShutter(1.0f, interval) * interval, 0.075, 1.0e-7);
            const double weight = std::pow(0.95 * 0.15, interval * 60.0);
            const double spread = std::sqrt(weight) / (1.0 - weight);
            EXPECT_NEAR(MotionShutter(0.15f, interval) / std::sqrt(7.0), spread, 1.0e-6);
            EXPECT_LT(MotionShutter(0.14f, interval), MotionShutter(0.15f, interval));
            EXPECT_GT(MotionShutter(0.16f, interval), MotionShutter(0.15f, interval));
        }
    }

    TEST(PostEffects, MotionShutterResetsOnDiscontinuitiesAndCapsExtremeRates) {
        EXPECT_EQ(MotionShutter(0.0f, 0.01), 0.0f);
        EXPECT_EQ(MotionShutter(1.0f, -0.01), 0.0f);
        EXPECT_EQ(MotionShutter(1.0f, 0.0), 0.0f);
        EXPECT_EQ(MotionShutter(1.0f, 0.101), 0.0f);
        EXPECT_EQ(MotionShutter(1.0f, 0.0001), 36.0f);
    }

    TEST(PostEffects, BloomRejection) {
        EXPECT_EQ(BloomPartialCutoff(0.82f, false), 0.0f) << "HDR must retain all bloom samples";
        for (int i = 0; i <= 1024; ++i) {
            const float threshold = 0.82f - 0.12f * (i / 1024.0f);
            const float cutoff = BloomPartialCutoff(threshold, true);
            // Worst case for every rejected channel, including all-white corners.
            const float brightest = std::nextafter(cutoff, 0.0f) + (1.0f + 1.0f + 1.0f + 1.0f) * 0.03125f;
            EXPECT_GT(cutoff, 0.0f) << "bloom rejection bound";
            EXPECT_LE((brightest - threshold) + kBloomKnee, 0.0f);
        }
    }

    TEST(PostEffects, RandomPlans) {
        std::mt19937 rng(31337);
        std::uniform_real_distribution<float> unit(0.0f, 1.2f);
        for (int trial = 0; trial < 50000; trial++) {
            PostEffectInputs in;
            in.width = 320 + static_cast<int>(rng() % 3000);
            in.height = 200 + static_cast<int>(rng() % 2000);
            in.renderScale = unit(rng) * 1.2f;
            in.upscaler = static_cast<int>(rng() % 5);
            in.antiAliasing = static_cast<int>(rng() % 4);
            in.bloom = rng() % 2 ? unit(rng) * 0.01f : 0.0f;
            in.motionBlur = rng() % 2 ? unit(rng) * 0.01f : 0.0f;
            in.menuBlur = rng() % 2 ? unit(rng) * 0.02f : 0.0f;
            in.disableUpscale = rng() % 8 == 0;
            in.disableSsr = rng() % 8 == 0;
            in.disableBloom = rng() % 8 == 0;
            in.disableBlur = rng() % 8 == 0;
            in.hasPostProgram = rng() % 4 != 0;
            in.hasTemporalProgram = rng() % 2;
            in.hasBloomProgram = rng() % 2;
            in.postFailed = rng() % 6 == 0;
            in.packSceneCopyWanted = rng() % 2;
            in.packRunning = rng() % 3 == 0;
            in.javaActive = rng() % 3 == 0;
            in.javaChainReady = rng() % 5 == 0;
            ASSERT_TRUE(Same(Reference(in), ChoosePostEffects(in))) << "trial " << trial;
        }
    }

    TEST(PostEffects, TheBlurOfAMenuHidesHalfTheResolution) {
        PostEffectInputs in;
        in.width = 2940;
        in.height = 1846;
        in.hasPostProgram = in.hasTemporalProgram = true;
        in.upscaler = temporalFilter;
        in.menuBlur = 20;
        const PostEffects menu = ChoosePostEffects(in);
        EXPECT_TRUE(menu.softened);
        EXPECT_EQ(menu.w, 1470);
        EXPECT_EQ(menu.h, 923);
        EXPECT_FALSE(menu.temporal) << "nobody sees what an upscaler adds behind the blur";
        in.renderScale = 0.25f;
        EXPECT_EQ(ChoosePostEffects(in).w, 735) << "a smaller resolution stays";
        in.renderScale = 1;
        in.menuBlur = 4;
        EXPECT_EQ(ChoosePostEffects(in).w, 2940) << "a light blur does not hide it";
        in.menuBlur = 20;
        in.packRunning = true;
        EXPECT_EQ(ChoosePostEffects(in).w, 2940) << "a shader pack has no menu blur";
        in.packRunning = false;
        in.disableBlur = true;
        EXPECT_EQ(ChoosePostEffects(in).w, 2940);
    }

    TEST(PostEffects, PluginActivation) {
        PostEffectInputs in;
        in.width = 1280;
        in.height = 720;
        in.hasPostProgram = true;
        EXPECT_FALSE(ChoosePostEffects(in).active) << "no offscreen pass for inactive plugin effect";
        in.modEffect = true;
        EXPECT_TRUE(ChoosePostEffects(in).active) << "plugin effect enables offscreen pass";
        in.postFailed = true;
        EXPECT_FALSE(ChoosePostEffects(in).active) << "failed post chain is not used";
        in.postFailed = false;
        in.hasPostProgram = false;
        EXPECT_FALSE(ChoosePostEffects(in).active) << "missing shader does not activate post chain";
    }

    TEST(PostEffects, AntiAliasingAndScaling) {
        PostEffectInputs in;
        in.width = 1280;
        in.height = 720;
        in.hasPostProgram = true;
        for (int quality : {1, 2, 4, 8, 16}) {
            in.antiAliasing = quality;
            EXPECT_TRUE(ChoosePostEffects(in).active) << "AA works at native resolution without an upscaler";
            EXPECT_FALSE(ChoosePostEffects(in).scaled);
        }
        in.antiAliasing = 0;
        in.upscaler = bilinearFilter;
        in.renderScale = 0.5f;
        EXPECT_TRUE(ChoosePostEffects(in).active) << "bilinear upscaler works without AA";
        EXPECT_TRUE(ChoosePostEffects(in).scaled);
        in.antiAliasing = 4;
        in.disableUpscale = true;
        EXPECT_TRUE(ChoosePostEffects(in).active) << "disabling upscale does not disable AA";
        EXPECT_FALSE(ChoosePostEffects(in).scaled);
    }

    TEST(PostEffects, TemporalJitter) {
        for (uint32_t frame = 0; frame < 200; frame++) {
            const uint32_t index = (frame % 16) + 1;
            const float jx = RefHalton(index, 2) - 0.5f, jy = RefHalton(index, 3) - 0.5f;
            for (bool originBottom : {false, true}) {
                const float ySign = originBottom ? 1.0f : -1.0f;
                const TemporalJitter jitter = JitterFor(frame, 1280, 720, originBottom);
                EXPECT_EQ(jitter.clip[0], 2.0f * jx / 1280.0f) << "jitter matches original";
                EXPECT_EQ(jitter.clip[1], 2.0f * jy / 720.0f);
                EXPECT_EQ(jitter.uv[0], jx / 1280.0f);
                EXPECT_EQ(jitter.uv[1], ySign * jy / 720.0f);
            }
        }
        EXPECT_EQ(JitterFor(0, 100, 100, true).x, JitterFor(16, 100, 100, true).x)
            << "jitter sequence repeats every 16 frames";

        float projection[16] = {};
        for (int column = 0; column < 4; column++)
            projection[column * 4 + 3] = static_cast<float>(column + 1);
        ApplyJitter(projection, 0.5f, -0.25f);
        EXPECT_EQ(projection[0], 0.5f) << "projection jitter offsets x and y";
        EXPECT_EQ(projection[4], 1.0f);
        EXPECT_EQ(projection[1], -0.25f);
        EXPECT_EQ(projection[13], -1.0f);
        EXPECT_EQ(projection[5], -0.5f);
    }
}
