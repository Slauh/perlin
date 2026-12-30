#include "world/level/levelgen/nether/Vines.hpp"
#include "world/level/levelgen/nether/Basalt.hpp"
#include "world/level/levelgen/nether/NetherFeatures.hpp"
#include "world/level/levelgen/nether/NetherView.hpp"

#include <cstdlib>

namespace perlin::server::nether {
    namespace {
        void PlaceFungi(SourceView& v, int64_t seed, int cx, int cz, bool warped) {
            const auto level = static_cast<uint32_t>(seed);
            const uint32_t ruleSeed = bedrock::FeatureRuleSeed(
                bedrock::DecorationSeed(level, bedrock::LargeFeatureMultipliers(level), cx, cz),
                bedrock::FeatureRuleHash(warped ? "minecraft:huge_warped_fungus_feature"
                                                : "minecraft:huge_crimson_fungus_feature"));
            bedrock::MersenneTwister scatter(ruleSeed), shape(ruleSeed);
            for (int n = 0; n < 8; ++n) {
                const int x = cx * 16 + scatter.NextInt(16), z = cz * 16 + scatter.NextInt(16),
                          y = scatter.NextInt(120);
                GrowHugeFungus(v, shape, x, y, z, warped);
            }
        }

        struct PlantRule {
            const char* name;
            uint8_t biome;
            int count, tries, minY;
            uint16_t FeatureBlocks::* block;
        };
        constexpr PlantRule kPlantRules[] = {
            {"minecraft:crimson_feature", kCrimsonForestId, 24, 24, 33, &FeatureBlocks::crimsonFungus},
            {"minecraft:crimson_fungus_warped_feature", kWarpedForestId, 1, 24, 33,
             &FeatureBlocks::crimsonFungus},
            {"minecraft:crimson_roots_feature", kCrimsonForestId, 80, 64, 0, &FeatureBlocks::crimsonRoots},
            {"minecraft:crimson_roots_soul_sand_valley_feature", kSoulSandValleyId, 1, 64, 0,
             &FeatureBlocks::crimsonRoots},
            {"minecraft:crimson_roots_warped_feature", kWarpedForestId, 1, 64, 0,
             &FeatureBlocks::crimsonRoots},
            {"minecraft:nether_sprouts_feature_rules", kWarpedForestId, 128, 64, 0, &FeatureBlocks::sprouts},
            {"minecraft:warped_fungus_crimson_feature", kCrimsonForestId, 2, 24, 33,
             &FeatureBlocks::warpedFungus},
            {"minecraft:warped_fungus_feature", kWarpedForestId, 20, 24, 33, &FeatureBlocks::warpedFungus},
            {"minecraft:warped_roots_feature", kWarpedForestId, 32, 64, 0, &FeatureBlocks::warpedRoots}};

        void PlaceRule(SourceView& v, const PlantRule& rule, uint32_t ruleSeed, int cx, int cz) {
            const auto& id = v.blocks;
            const uint16_t plant = id.*rule.block;
            bedrock::MersenneTwister scatter(ruleSeed), shape(ruleSeed);
            const auto triangle = [&](int radius) {
                return shape.NextInt(radius + 1) + shape.NextInt(radius + 1) - radius;
            };
            for (int n = 0; n < rule.count; ++n) {
                const int x = cx * 16 + scatter.NextInt(16), z = cz * 16 + scatter.NextInt(16),
                          y = rule.minY + scatter.NextInt(120 - rule.minY);
                for (int k = 0; k < rule.tries; ++k) {
                    const int pz = z + triangle(8), py = y + triangle(4), px = x + triangle(8);
                    shape.Skip(1);
                    if (!v.Air(px, py, pz)) {
                        continue;
                    }
                    const uint16_t below = v.Get(px, py - 1, pz);
                    if (below == id.warpedNylium || below == id.crimsonNylium ||
                        (plant != id.sprouts && below == id.soulSoil)) {
                        v.Set(px, py, pz, plant);
                    }
                }
            }
        }
    }

    void PlaceBiomeFeatures(SourceView& region, uint8_t biome, int64_t seed, int cx, int cz) {
        auto population = DecorationRandom(seed, cx, cz);
        const auto base = population.Seed();
        auto run = [&](std::string_view name, int attempts, int ceiling, auto feature) {
            const auto salt = bedrock::FeatureRuleSeed(base, bedrock::FeatureRuleHash(name));
            bedrock::MersenneTwister scatter(salt), shape(salt);
            for (int i = 0; i < attempts; ++i) {
                const int x = cx * 16 + scatter.NextInt(16);
                const int z = cz * 16 + scatter.NextInt(16);
                const int y = scatter.NextInt(ceiling);
                feature(region, x, y, z, shape);
            }
        };
        if (biome == kBasaltDeltasId) {
            run("minecraft:basalt_columns_feature", 5, 124, BasaltColumns<SourceView>);
            run("minecraft:delta_feature", 50, 124, LavaDelta<SourceView>);
        }
        if (biome == kSoulSandValleyId)
            run("minecraft:basalt_pillar_feature", int(std::round(10.f + 10.f * population.NextFloat())), 124,
                HangingPillar<SourceView>);
        if (biome == kCrimsonForestId || biome == kWarpedForestId) {
            const bool warped = biome == kWarpedForestId;
            PlaceFungi(region, seed, cx, cz, warped);
            if (warped)
                run("minecraft:twisting_vines_cluster_feature", 5, 120, TwistingCluster);
            else
                run("minecraft:weeping_vines_cluster_feature", 10, 124, WeepingCluster);
        }
        for (const auto& rule : kPlantRules)
            if (biome == rule.biome)
                PlaceRule(region, rule, bedrock::FeatureRuleSeed(base, bedrock::FeatureRuleHash(rule.name)),
                          cx, cz);
    }
}
