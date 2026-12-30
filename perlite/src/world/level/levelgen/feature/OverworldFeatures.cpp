#include "world/level/levelgen/DecorationOrder.hpp"
#include "world/level/levelgen/feature/OverworldFeatures.hpp"

#include "world/level/levelgen/Generator.hpp"
#include "world/level/levelgen/bedrock/BiomeTags.hpp"

#include "world/level/levelgen/bedrock/Surface.hpp"
#include <cmath>
#include <algorithm>
#include <iterator>
#include <string>

namespace perlin::server::bedrock {
    namespace {
        using Rule = OverworldFeatures::Rule;

        // The name of a rule seeds its random.
        Rule Underground(std::string_view name, std::string_view biomes, int count, int low, int high,
                         Feature feature) {
            return {FeatureRuleHash(name), BiomesTagged(biomes), count, 1.0,
                    std::pair{low, high},  std::move(feature)};
        }
        Rule OnSurface(std::string_view name, std::string_view biomes, int count, Feature feature,
                       double chance = 1.0) {
            return {FeatureRuleHash(name), BiomesTagged(biomes), count, chance,
                    std::nullopt,          std::move(feature)};
        }

        BlockId Plant(std::string_view name) {
            return Blocks::Get().Id(name);
        }

        std::vector<Rule> UndergroundRules() {
            const Ore gold("gold_ore", 9, 0.5f);
            return {
                Underground("perlite:badlands_extra_gold", "badlands", 20, 32, 128, gold),
                Underground("perlite:coal_ore_overworld_rule", "overworld", 20, 0, 256, Ore("coal_ore", 17)),
                Underground("perlite:copper_ore_overworld_rule", "overworld", 12, -16, 112,
                            Ore("copper_ore", 10)),
                Underground("perlite:diamond_ore_overworld_rule", "overworld", 6, -64, 16,
                            Ore("diamond_ore", 7, 0.5f)),
                Underground("perlite:dripstone", "dripstone_caves", 64, -48, 48, PointedDripstone()),
                Underground("perlite:emerald_ore_mountain_rule", "mountain", 5, -16, 256,
                            Ore("emerald_ore", 3)),
                Underground("perlite:gold_ore_overworld_rule", "overworld", 4, -64, 32, gold),
                Underground("perlite:iron_ore_overworld_rule", "overworld", 14, -64, 72, Ore("iron_ore", 9)),
                Underground("perlite:lapis_ore_overworld_rule", "overworld", 4, -64, 64, Ore("lapis_ore", 7)),
                Underground("perlite:moss", "lush_caves", 48, -48, 48, MossVegetation()),
                Underground("perlite:redstone_ore_overworld_rule", "overworld", 8, -64, 16,
                            Ore("redstone_ore", 8)),
            };
        }

        std::vector<Rule> BedrockUndergroundRules() {
            using Draw = Rule::Draw;
            std::vector<Rule> result;
            auto add = [&](std::string_view id, std::string_view tag, std::string_view block, int tries,
                           int low, int high, int size, float discard, Ore::Host host, Draw draw,
                           int denominator) {
                auto rule = Underground(id, tag, tries, low, high, Ore(block, size, discard, host));
                rule.draw = draw;
                rule.denominator = denominator;
                if (tag == "overworld" && block == "copper_ore")
                    rule.biomes &= ~BiomesTagged("dripstone_caves");
                result.push_back(std::move(rule));
            };
            add("minecraft:overworld_underground_tuff_feature", "overworld", "tuff", 2, -64, 0, 64, 0.0f,
                Ore::Host::Both, Draw::Uniform, 1);
            add("minecraft:overworld_underground_emerald_ore_feature", "mountain", "emerald_ore", 100, -16,
                480, 3, 0.0f, Ore::Host::Paired, Draw::Triangle, 1);
            add("minecraft:mountains_underground_coal_ore_feature", "mountain", "coal_ore", 20, 128, 256, 17,
                0.5f, Ore::Host::Paired, Draw::Uniform, 1);
            add("minecraft:mesa_underground_gold_ore_feature", "badlands", "gold_ore", 50, 32, 256, 9, 0.0f,
                Ore::Host::Paired, Draw::Uniform, 1);
            add("minecraft:lush_caves_underground_clay_ore_feature", "lush_caves", "clay", 46, -64, 256, 33,
                0.0f, Ore::Host::Stone, Draw::Default, 1);
            add("minecraft:dripstone_caves_underground_copper_ore_feature", "dripstone_caves", "copper_ore",
                16, -16, 112, 20, 0.0f, Ore::Host::Paired, Draw::Triangle, 1);
            add("minecraft:overworld_underground_iron_ore_upper_feature", "overworld", "iron_ore", 90, 80,
                384, 10, 0.0f, Ore::Host::Paired, Draw::Triangle, 1);
            add("minecraft:overworld_underground_iron_ore_small_feature", "overworld", "iron_ore", 10, -64,
                72, 4, 0.0f, Ore::Host::Paired, Draw::Uniform, 1);
            add("minecraft:overworld_underground_gold_ore_lower_feature", "overworld", "gold_ore", 1, -64,
                -48, 9, 0.5f, Ore::Host::Paired, Draw::Uniform, 2);
            add("minecraft:overworld_underground_iron_ore_middle_feature", "overworld", "iron_ore", 10, -24,
                56, 10, 0.0f, Ore::Host::Paired, Draw::Triangle, 1);
            add("minecraft:overworld_underground_lapis_ore_feature", "overworld", "lapis_ore", 2, -32, 32, 7,
                0.0f, Ore::Host::Paired, Draw::Triangle, 1);
            add("minecraft:overworld_underground_redstone_ore_feature", "overworld", "redstone_ore", 4, -64,
                15, 8, 0.0f, Ore::Host::Paired, Draw::Uniform, 1);
            add("minecraft:overworld_underground_andesite_lower_feature", "overworld", "andesite", 2, 0, 60,
                64, 0.0f, Ore::Host::Stone, Draw::Uniform, 1);
            add("minecraft:overworld_underground_coal_ore_lower_feature", "overworld", "coal_ore", 20, 0, 192,
                17, 0.5f, Ore::Host::Paired, Draw::Triangle, 1);
            add("minecraft:overworld_underground_coal_ore_upper_feature", "overworld", "coal_ore", 30, 136,
                320, 17, 0.0f, Ore::Host::Paired, Draw::Uniform, 1);
            add("minecraft:overworld_underground_diamond_ore_feature_square", "overworld", "diamond_ore", 2,
                -64, -4, 4, 0.5f, Ore::Host::Paired, Draw::Uniform, 1);
            add("minecraft:overworld_underground_granite_upper_feature", "overworld", "granite", 1, 64, 128,
                64, 0.0f, Ore::Host::Stone, Draw::Uniform, 6);
            add("minecraft:overworld_underground_diamond_ore_feature", "overworld", "diamond_ore", 7, -144,
                16, 4, 0.5f, Ore::Host::Paired, Draw::Triangle, 1);
            add("minecraft:overworld_underground_diorite_lower_feature", "overworld", "diorite", 2, 0, 60, 64,
                0.0f, Ore::Host::Stone, Draw::Uniform, 1);
            add("minecraft:overworld_underground_copper_ore_feature", "overworld", "copper_ore", 16, -16, 112,
                10, 0.0f, Ore::Host::Paired, Draw::Triangle, 1);
            add("minecraft:overworld_underground_diamond_ore_buried_feature", "overworld", "diamond_ore", 4,
                -144, 16, 8, 1.0f, Ore::Host::Paired, Draw::Triangle, 1);
            add("minecraft:overworld_underground_diamond_ore_large_feature", "overworld", "diamond_ore", 1,
                -144, 16, 12, 0.7f, Ore::Host::Paired, Draw::Triangle, 9);
            add("minecraft:overworld_underground_lapis_ore_buried_feature", "overworld", "lapis_ore", 4, -64,
                64, 7, 1.0f, Ore::Host::Paired, Draw::Uniform, 1);
            add("minecraft:overworld_underground_gold_ore_feature", "overworld", "gold_ore", 4, -64, 32, 9,
                0.5f, Ore::Host::Paired, Draw::Triangle, 1);
            add("minecraft:overworld_underground_diorite_upper_feature", "overworld", "diorite", 1, 64, 128,
                64, 0.0f, Ore::Host::Stone, Draw::Uniform, 6);
            add("minecraft:overworld_underground_granite_lower_feature", "overworld", "granite", 2, 0, 60, 64,
                0.0f, Ore::Host::Stone, Draw::Uniform, 1);
            add("minecraft:overworld_underground_andesite_upper_feature", "overworld", "andesite", 1, 64, 128,
                64, 0.0f, Ore::Host::Stone, Draw::Uniform, 6);
            add("minecraft:overworld_underground_redstone_ore_lower_feature", "overworld", "redstone_ore", 8,
                -96, -32, 8, 0.0f, Ore::Host::Paired, Draw::Triangle, 1);
            add("minecraft:overworld_underground_gravel_ore_feature", "overworld", "gravel", 14, -64, 320, 33,
                0.0f, Ore::Host::Both, Draw::Uniform, 1);
            add("minecraft:overworld_underground_dirt_feature", "overworld", "dirt", 7, 0, 160, 33, 0.0f,
                Ore::Host::Stone, Draw::Uniform, 1);

            result.push_back(
                Underground("perlite:dripstone", "dripstone_caves", 64, -48, 48, PointedDripstone()));
            result.push_back(Underground("perlite:moss", "lush_caves", 48, -48, 48, MossVegetation()));
            return result;
        }

        std::vector<Rule> SurfaceRules() {
            using Soil = PlantPatch::Soil;
            const Tree oak("oak", 4, 7);
            const StackedPlant reeds("reeds", 12, 1, 3, false);
            const Blocks& blocks = Blocks::Get();
            const BlockId ripeBerries = blocks.With(blocks.Id("sweet_berry_bush"), "growth", int32_t{3});
            return {
                OnSurface("perlite:gravel_ocean", "ocean", 2, SedimentDisk("gravel", 6, 2)),
                OnSurface("perlite:clay_river", "river", 2, SedimentDisk("clay", 4, 1)),
                OnSurface("perlite:sand_ocean", "ocean", 2, SedimentDisk("sand", 7, 2)),
                OnSurface("perlite:acacia_tree_savanna", "savanna", 2, Tree("acacia", 5, 8)),
                OnSurface("perlite:bamboo_bamboo_jungle", "bamboo_jungle", 18,
                          StackedPlant("bamboo", 1, 3, 9, true)),
                OnSurface("perlite:birch_tree_birch", "birch", 6, Tree("birch", 5, 7)),
                OnSurface("perlite:brown_mushroom_conifer", "conifer", 3,
                          PlantPatch(Plant("brown_mushroom"), 1, Soil::Any), 0.3),
                OnSurface("perlite:cactus_desert", "desert", 7, StackedPlant("cactus", 8, 1, 3, false)),
                OnSurface("perlite:cherry_tree_cherry_grove", "cherry_grove", 5, Tree("cherry", 5, 8)),
                OnSurface("perlite:dark_oak_tree_dark_forest", "dark_forest", 7, Tree("dark_oak", 5, 8)),
                OnSurface("perlite:dead_bush_desert", "desert", 5,
                          PlantPatch(Plant("deadbush"), 1, Soil::Dry)),
                OnSurface("perlite:firefly_bush_cluster_swamp", "swamp", 4,
                          PlantPatch(Plant("firefly_bush"), 12, Soil::Fertile), 0.4),
                OnSurface("perlite:huge_mushroom_mushroom_fields", "mushroom_fields", 8, HugeMushroom()),
                OnSurface("perlite:jungle_tree_jungle", "jungle", 8, Tree("jungle", 7, 13)),
                OnSurface("perlite:kelp_ocean", "ocean", 12, Kelp()),
                OnSurface("perlite:leaf_litter_oak_woods", "oak_woods", 12, LeafLitter()),
                OnSurface("perlite:melon_jungle", "jungle", 3,
                          PlantPatch(Plant("melon_block"), 32, Soil::Fertile), 0.25),
                OnSurface("perlite:oak_grassland", "grassland", 1, oak, 0.12),
                OnSurface("perlite:oak_tree_oak_woods", "oak_woods", 5, oak),
                OnSurface("perlite:pickle_warm_ocean", "warm_ocean", 8, SeaPickles()),
                OnSurface("perlite:pumpkin_grassland", "grassland", 3,
                          PlantPatch(Plant("pumpkin"), 32, Soil::Fertile), 0.08),
                OnSurface("perlite:red_mushroom_dark_forest", "dark_forest", 3,
                          PlantPatch(Plant("red_mushroom"), 1, Soil::Any), 0.25),
                OnSurface("perlite:reeds_river", "river", 6, reeds),
                OnSurface("perlite:reeds_swamp", "swamp", 6, reeds),
                OnSurface("perlite:seagrass_ocean", "ocean", 30, Seagrass()),
                OnSurface("perlite:seagrass_river", "river", 10, Seagrass()),
                OnSurface("perlite:spruce_tree_conifer", "conifer", 8, Tree("spruce", 6, 12, true)),
                OnSurface("perlite:sweet_berry_bush_conifer", "conifer", 6,
                          PlantPatch(ripeBerries, 1, Soil::Fertile), 0.3),
            };
        }

        std::vector<Rule> FlowerRules() {
            return {
                OnSurface("perlite:allium_flower_forest", "flower_forest", 4, Flower("allium")),
                OnSurface("perlite:azure_bluet_flowers", "flowers", 4, Flower("azure_bluet")),
                OnSurface("perlite:blue_orchid_swamp", "swamp", 5, Flower("blue_orchid")),
                OnSurface("perlite:cornflower_flowers", "flowers", 3, Flower("cornflower")),
                OnSurface("perlite:dandelion_grassland", "grassland", 4, Flower("dandelion")),
                OnSurface("perlite:fern_conifer", "conifer", 8, Flower("fern")),
                OnSurface("perlite:lily_of_the_valley_forest", "forest", 2, Flower("lily_of_the_valley")),
                OnSurface("perlite:oxeye_daisy_flowers", "flowers", 4, Flower("oxeye_daisy")),
                OnSurface("perlite:poppy_temperate_land", "temperate_land", 3, Flower("poppy")),
                OnSurface("perlite:short_grass_temperate_land", "temperate_land", 22, Flower("short_grass")),
            };
        }
    }

    // Features of one source chunk.
    struct SourcePass {
        RegionView& view;
        ChunkPos source;
        uint32_t seed;

        uint8_t BiomeAt(const Rule& rule, const IVec3& p) const {
            const ChunkColumn& column = view.Raw(p.x, p.z);
            return rule.heights ? column.BlockNetBiome(p.x & 15, p.y, p.z & 15)
                                : column.NetBiome(p.x & 15, p.z & 15);
        }

        void Run(const Rule& rule, uint8_t biome, bool single) {
            const uint32_t ruleSeed = FeatureRuleSeed(seed, rule.salt);
            MersenneTwister scatter(ruleSeed);
            if (std::holds_alternative<ForestRock>(rule.feature)) {
                if (!single && BiomeAt(rule, {source.x * 16, 0, source.z * 16}) != biome)
                    return;
                const int count = scatter.NextInt(3);
                for (int n = 0; n < count; ++n) {
                    const int z = source.z * 16 + scatter.NextInt(16);
                    const int x = source.x * 16 + scatter.NextInt(16);
                    const IVec3 origin{x, view.Surface(x, z), z};
                    ForestRock{}.Place(view, origin, scatter);
                }
                return;
            }
            if (rule.denominator > 1 && scatter.NextInt(rule.denominator) != 0)
                return;
            if (rule.chance < 1.0 && scatter.NextFloat() >= rule.chance) {
                return;
            }
            if (rule.draw == Rule::Draw::SeagrassPatch) {
                const int z = source.z * 16 + scatter.NextInt(16);
                const int x = source.x * 16 + scatter.NextInt(16);
                if (!single && BiomeAt(rule, {x, view.Surface(x, z), z}) != biome)
                    return;
                MersenneTwister patch(ruleSeed);
                auto offset = [&] {
                    const int first = patch.NextInt(9);
                    return first + patch.NextInt(9) - 8;
                };
                const auto& plant = std::get<Seagrass>(rule.feature);
                for (int i = 0; i < rule.count; ++i) {
                    const int pz = z + offset();
                    const int px = x + offset();
                    plant.Place(view, {px, view.Surface(px, pz), pz}, patch, true);
                }
                return;
            }
            if (rule.draw == Rule::Draw::KelpNoise) {
                static const PerlinSimplex noise = [] {
                    MersenneTwister rng(2345);
                    return PerlinSimplex(rng, 1, false);
                }();
                const int count = static_cast<int>(
                    std::ceil(noise.Sum2d(source.x * 16 / 80.f, source.z * 16 / 80.f) * rule.count));
                MersenneTwister shape(ruleSeed);
                const auto& kelp = std::get<Kelp>(rule.feature);
                for (int i = 0; i < count; ++i) {
                    const int z = source.z * 16 + scatter.NextInt(16);
                    const int x = source.x * 16 + scatter.NextInt(16);
                    const IVec3 pos{x, view.Surface(x, z), z};
                    if (single || BiomeAt(rule, pos) == biome)
                        kelp.Place(view, pos, shape, true);
                }
                return;
            }
            std::optional<MersenneTwister> shape;
            for (int i = 0; i < rule.count; ++i) {
                IVec3 p;
                if (rule.draw != Rule::Draw::Default) {
                    p.z = source.z * 16 + scatter.NextInt(16);
                    auto [low, high] = *rule.heights;
                    const int range = high - low;
                    if (rule.draw == Rule::Draw::Triangle) {
                        p.y = low + scatter.NextInt(range / 2 + 1);
                        p.y += scatter.NextInt(range - range / 2 + 1);
                    } else
                        p.y = low + scatter.NextInt(range);
                    p.x = source.x * 16 + scatter.NextInt(16);
                } else {
                    p.x = source.x * 16 + scatter.NextInt(16);
                    p.z = source.z * 16 + scatter.NextInt(16);
                    p.y = rule.heights ? rule.heights->first +
                                             scatter.NextInt(rule.heights->second - rule.heights->first)
                                       : view.Surface(p.x, p.z);
                }
                if (!single && BiomeAt(rule, p) != biome) {
                    continue;
                }
                if (!shape) {
                    shape.emplace(ruleSeed);
                }
                std::visit(
                    [&](const auto& feature) {
                        feature.Place(view, p, *shape);
                    },
                    rule.feature);
            }
        }
    };

    OverworldFeatures::OverworldFeatures(int64_t worldSeed, bool java)
        : javaSeed(java ? std::optional{worldSeed} : std::nullopt), seed(static_cast<uint32_t>(worldSeed)),
          multipliers(LargeFeatureMultipliers(seed)), rules() {
        if (!java) {
            auto rocks =
                OnSurface("minecraft:mega_taiga_first_forest_rock_feature", "mega_taiga", 1, ForestRock{});
            rocks.biomes |= BiomesTagged("old_growth_spruce_taiga");
            rules.push_back(std::move(rocks));
            rules.push_back(OnSurface("minecraft:ice_plains_spikes_first_ice_spike_feature", "ice_spikes", 3,
                                      WinterIce{false}));
            rules.push_back(OnSurface("minecraft:ice_plains_spikes_first_ice_patch_feature", "ice_spikes", 2,
                                      WinterIce{true}));
        }
        passEnds[0] = rules.size();
        std::ranges::move(java ? UndergroundRules() : BedrockUndergroundRules(), std::back_inserter(rules));
        passEnds[1] = rules.size();
        auto surface = SurfaceRules();
        if (!java)
            std::erase_if(surface, [](const Rule& rule) {
                return std::holds_alternative<Kelp>(rule.feature) ||
                       std::holds_alternative<Seagrass>(rule.feature);
            });
        std::ranges::move(surface, std::back_inserter(rules));
        if (java) {
            for (auto& rule : rules)
                if (auto* tree = std::get_if<Tree>(&rule.feature))
                    tree->bedrockShape = false;
        } else {
            rules.push_back(OnSurface("perlite:pale_oak", "pale_garden", 7, Tree("pale_oak", 6, 9)));
            rules.push_back(OnSurface("perlite:forest_birch", "forest", 1, Tree("birch", 5, 8)));
            rules.push_back(OnSurface("perlite:swamp_oak", "swampland", 3, Tree("oak", 5, 9)));
            rules.push_back(OnSurface("perlite:badlands_oak", "wooded_badlands", 2, Tree("oak", 4, 7)));
        }
        passEnds[2] = rules.size();
        if (!java) {
            const auto shallow = BiomesTagged("ocean") & ~BiomesTagged("deep_ocean") &
                                 ~BiomesTagged("tropical_water") & ~BiomesTagged("salmon_water");
            const auto luke = BiomesTagged("lukewarm_ocean") | BiomesTagged("deep_lukewarm_ocean");
            auto kelp = [&](std::string_view name, auto mask, int count) {
                auto rule = OnSurface(name, "ocean", count, Kelp{});
                rule.biomes = mask;
                rule.draw = Rule::Draw::KelpNoise;
                rules.push_back(std::move(rule));
            };
            kelp("minecraft:ocean_after_surface_kelp_feature_rules", BiomesTagged("cod_water") & ~luke, 120);
            kelp("minecraft:lukewarm_ocean_after_surface_kelp_feature_rules", luke, 80);
            auto patch = [&](std::string name, auto mask, int count, float tall) {
                Seagrass grass;
                grass.tallChance = tall;
                auto rule = OnSurface("minecraft:" + name + "_after_surface_seagrass_feature_rules", "ocean",
                                      count, grass);
                rule.biomes = mask;
                rule.draw = Rule::Draw::SeagrassPatch;
                rules.push_back(std::move(rule));
            };
            patch("cold_ocean", BiomesTagged("cold_ocean"), 32, .3f);
            patch("deep_cold_ocean", BiomesTagged("deep_cold_ocean"), 40, .8f);
            patch("deep_ocean", BiomesTagged("deep_ocean"), 48, .8f);
            patch("deep_warm_ocean", BiomesTagged("deep_lukewarm_ocean") | BiomesTagged("deep_warm_ocean"),
                  80, .8f);
            patch("mangrove_swamp", BiomesTagged("mangrove_swamp"), 64, .6f);
            patch("ocean", shallow, 48, .3f);
            patch("river", BiomesTagged("river"), 48, .4f);
            patch("swamp", BiomesTagged("swamp") & ~BiomesTagged("mangrove_swamp"), 64, .6f);
            patch("warm_ocean", BiomesTagged("warm_ocean") | BiomesTagged("lukewarm_ocean"), 80, .3f);
        }
        std::ranges::move(FlowerRules(), std::back_inserter(rules));
        passEnds[3] = rules.size();
    }

    SourceBlocks OverworldFeatures::BlocksOf(ChunkPos source, ChunkPos center,
                                             const ChunkColumn* const region[], RawSurface& surface) const {
        RegionView view(center, source, region, surface);
        uint32_t local = DecorationSeed(seed, multipliers, source.x, source.z);
        if (javaSeed) {
            Xoroshiro random(*javaSeed);
            const auto a = random.NextLong() | 1LL, b = random.NextLong() | 1LL;
            const auto decoration = WrapAdd(WrapMul(source.x * 16, a), WrapMul(source.z * 16, b)) ^ *javaSeed;
            local = static_cast<uint32_t>(MixStafford13(decoration));
        }
        SourcePass pass{view, source, local};
        const auto biomes =
            region[DecorationSlot(source.x - center.x, source.z - center.z)]->DecorationBiomes();
        size_t first = 0;
        for (const size_t end : passEnds) {
            for (const uint8_t biome : biomes) {
                for (size_t i = first; i < end; ++i) {
                    if (rules[i].biomes.test(biome)) {
                        pass.Run(rules[i], biome, !javaSeed && biomes.size() == 1);
                    }
                }
            }
            first = end;
        }
        if (!javaSeed) {
            static const auto excluded = BiomesTagged("deep_dark") | BiomesTagged("ice_spikes") |
                                         BiomesTagged("frozen_ocean") | BiomesTagged("deep_frozen_ocean");
            MersenneTwister random(
                FeatureRuleSeed(local, FeatureRuleHash("minecraft:overworld_surface_springs_feature")));
            for (int i = 0; i < 45; ++i) {
                const bool lava = i >= 25;
                const int z = source.z * 16 + random.NextInt(16);
                const int y = kMinY + (lava ? 8 + random.NextInt(random.NextInt(random.NextInt(240)))
                                            : random.NextInt(256));
                const int x = source.x * 16 + random.NextInt(16);
                if (lava && excluded.test(view.Raw(x, z).BlockNetBiome(x & 15, y, z & 15)))
                    continue;
                Spring{lava}.Place(view, {x, y, z}, random);
            }
        }
        return view.TakeBlocks();
    }

    void OverworldFeatures::Decorate(ChunkPos pos, const ChunkColumn* const region[],
                                     ChunkColumn& out) const {
        RawSurface surface(pos, region);
        auto apply = [&](int dx, int dz) {
            const ChunkPos source{pos.x + dx, pos.z + dz};
            const auto written = sources.Get(source.x, source.z, [&] {
                return BlocksOf(source, pos, region, surface);
            });
            written->PlaceIn(out, -dx, -dz, !javaSeed);
        };
        if (!javaSeed)
            ForDecorationSources(pos.x, pos.z, apply);
        else
            for (int dz = -1; dz <= 1; ++dz)
                for (int dx = -1; dx <= 1; ++dx)
                    apply(dx, dz);
    }
}
