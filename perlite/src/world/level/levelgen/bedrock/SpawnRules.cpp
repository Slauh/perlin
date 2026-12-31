#include "world/level/levelgen/bedrock/SpawnRules.hpp"

#include "world/level/levelgen/bedrock/BiomeTags.hpp"

#include <algorithm>

namespace perlin::server::bedrock {
    namespace {
        using Category = SpawnRules::Category;
        using Range = SpawnRules::Range;

        constexpr std::string_view kSnowyGrass[] = {"minecraft:grass_block", "minecraft:snow",
                                                    "minecraft:snow_layer"};
        constexpr std::string_view kOldTaiga[] = {"minecraft:podzol", "minecraft:grass_block",
                                                  "minecraft:coarse_dirt"};
        constexpr std::string_view kGrass[] = {"minecraft:grass_block"};
        constexpr std::string_view kRabbit[] = {"minecraft:grass_block", "minecraft:snow",
                                                "minecraft:sand", "minecraft:snow_layer"};
        constexpr std::string_view kMountain[] = {"minecraft:stone",
                                                  "minecraft:granite",
                                                  "minecraft:polished_granite",
                                                  "minecraft:diorite",
                                                  "minecraft:polished_diorite",
                                                  "minecraft:andesite",
                                                  "minecraft:polished_andesite",
                                                  "minecraft:snow",
                                                  "minecraft:powder_snow",
                                                  "minecraft:snow_layer",
                                                  "minecraft:packed_ice",
                                                  "minecraft:gravel"};
        constexpr std::string_view kArmadillo[] = {
            "minecraft:grass_block",           "minecraft:red_sand",       "minecraft:coarse_dirt",
            "minecraft:brown_terracotta",      "minecraft:hardened_clay",  "minecraft:orange_terracotta",
            "minecraft:light_gray_terracotta", "minecraft:red_terracotta", "minecraft:white_terracotta",
            "minecraft:yellow_terracotta"};
        constexpr std::string_view kIce[] = {"minecraft:ice"};

        struct Place {
            bool surface, underground, water;
        };
        constexpr Place kOpen{true, false, false}, kAnywhere{true, true, false}, kCaves{false, true, false},
            kWater{true, true, true}, kDeepWater{false, true, true};

        struct Entry {
            std::string_view type;
            Category category;
            std::string_view biomes;
            int weight, minCount, maxCount;
            Range brightness, heights;
            Place place;
            std::span<const std::string_view> ground;
        };
        // In the order the weighted pick goes through them.
        constexpr Entry kEntries[] = {
            {"armadillo", Category::Creature, "savanna", 10, 2, 3, {7, 15}, {-64, 319}, kOpen, kArmadillo},
            {"armadillo", Category::Creature, "badlands", 2, 1, 2, {7, 15}, {-64, 319}, kOpen, kArmadillo},
            {"bat", Category::Ambient, "hostile_overworld", 10, 1, 2, {0, 7}, {-64, 63}, kCaves, {}},
            {"bogged", Category::Monster, "swamp", 40, 1, 3, {0, 7}, {-64, 319}, kAnywhere, {}},
            {"chicken", Category::Creature, "temperate_land", 10, 2, 4, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"cod", Category::Water, "cod_water", 12, 3, 6, {0, 15}, {30, 63}, kWater, {}},
            {"cow", Category::Creature, "temperate_land", 8, 2, 3, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"creeper", Category::Monster, "hostile_overworld", 80, 1, 3, {0, 7}, {-64, 319}, kAnywhere, {}},
            {"dolphin", Category::Water, "tropical_water", 4, 1, 2, {0, 15}, {45, 63}, kWater, {}},
            {"donkey", Category::Creature, "horse_plains", 1, 1, 3, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"donkey", Category::Creature, "savanna", 1, 1, 1, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"donkey", Category::Creature, "meadow", 1, 1, 2, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"drowned", Category::Monster, "ocean", 8, 1, 2, {0, 7}, {-64, 63}, kWater, {}},
            {"drowned", Category::Monster, "river", 12, 1, 2, {0, 7}, {-64, 63}, kWater, {}},
            {"enderman", Category::Monster, "hostile_overworld", 10, 1, 2, {0, 7}, {-64, 319}, kAnywhere, {}},
            {"fox", Category::Creature, "taiga_land", 8, 2, 4, {7, 15}, {-64, 319}, kOpen, {}},
            {"fox", Category::Creature, "grove", 4, 2, 4, {7, 15}, {-64, 319}, kOpen, {}},
            {"fox", Category::Creature, "dappled_forest", 4, 2, 4, {7, 15}, {-64, 319}, kOpen, {}},
            {"frog", Category::Water, "swamp", 5, 1, 3, {0, 15}, {50, 80}, kWater, {}},
            {"glow_squid", Category::Water, "hostile_overworld", 10, 2, 4, {0, 0}, {-64, 30}, kDeepWater, {}},
            {"goat", Category::Creature, "goat_peaks", 5, 1, 3, {7, 15}, {-64, 319}, kOpen, kMountain},
            {"horse", Category::Creature, "horse_plains", 4, 2, 6, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"horse", Category::Creature, "savanna", 1, 2, 6, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"husk", Category::Monster, "desert", 80, 1, 3, {0, 7}, {-64, 319}, kAnywhere, {}},
            {"llama", Category::Creature, "savanna", 8, 4, 4, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"llama", Category::Creature, "extreme_hills", 5, 4, 6, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"mooshroom", Category::Creature, "mushroom_fields", 8, 4, 8, {9, 15}, {-64, 319}, kOpen, {}},
            {"ocelot", Category::Creature, "jungle", 30, 1, 2, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"parrot", Category::Creature, "jungle", 40, 1, 2, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"pig", Category::Creature, "temperate_land", 10, 1, 3, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"pig", Category::Creature, "cherry_grove", 10, 1, 3, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"polar_bear", Category::Creature, "frozen_land", 1, 1, 2, {7, 15}, {-64, 319}, kOpen, {}},
            {"polar_bear", Category::Creature, "frozen_ocean", 5, 1, 2, {7, 15}, {-64, 319}, kOpen, kIce},
            {"polar_bear",
             Category::Creature,
             "deep_frozen_ocean",
             5,
             1,
             2,
             {7, 15},
             {-64, 319},
             kOpen,
             kIce},
            {"pufferfish", Category::Water, "tropical_water", 8, 1, 3, {0, 15}, {30, 63}, kWater, {}},
            {"rabbit", Category::Creature, "rabbit_land", 4, 2, 3, {7, 15}, {-64, 319}, kOpen, kRabbit},
            {"rabbit", Category::Creature, "grove", 8, 2, 3, {7, 15}, {-64, 319}, kOpen, kRabbit},
            {"rabbit", Category::Creature, "flower_meadow", 2, 2, 6, {7, 15}, {-64, 319}, kOpen, kRabbit},
            {"rabbit", Category::Creature, "dappled_forest", 4, 2, 4, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"salmon", Category::Water, "salmon_water", 12, 2, 5, {0, 15}, {30, 63}, kWater, {}},
            {"sheep", Category::Creature, "temperate_land", 12, 2, 3, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"sheep", Category::Creature, "flower_meadow", 2, 2, 4, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"skeleton", Category::Monster, "hostile_overworld", 80, 1, 4, {0, 7}, {-64, 319}, kAnywhere, {}},
            {"spider", Category::Monster, "hostile_overworld", 80, 1, 3, {0, 7}, {-64, 319}, kAnywhere, {}},
            {"squid", Category::Water, "ocean", 10, 1, 4, {0, 15}, {30, 63}, kWater, {}},
            {"squid", Category::Water, "river", 6, 1, 3, {0, 15}, {30, 63}, kWater, {}},
            {"stray", Category::Monster, "snowy_plains", 65, 1, 3, {0, 7}, {-64, 319}, kAnywhere, {}},
            {"tropicalfish", Category::Water, "tropical_water", 18, 3, 8, {0, 15}, {30, 63}, kWater, {}},
            {"witch", Category::Monster, "hostile_overworld", 5, 1, 1, {0, 7}, {-64, 319}, kAnywhere, {}},
            {"wolf", Category::Creature, "taiga", 8, 4, 4, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"wolf", Category::Creature, "snowy_taiga", 8, 4, 4, {7, 15}, {-64, 319}, kOpen, kSnowyGrass},
            {"wolf",
             Category::Creature,
             "old_growth_pine_taiga",
             8,
             2,
             4,
             {7, 15},
             {-64, 319},
             kOpen,
             kOldTaiga},
            {"wolf",
             Category::Creature,
             "old_growth_spruce_taiga",
             8,
             4,
             4,
             {7, 15},
             {-64, 319},
             kOpen,
             kOldTaiga},
            {"wolf", Category::Creature, "sparse_jungle", 8, 2, 4, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"wolf", Category::Creature, "grove", 1, 1, 1, {7, 15}, {-64, 319}, kOpen, kSnowyGrass},
            {"wolf", Category::Creature, "savanna_plateau", 8, 4, 8, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"wolf", Category::Creature, "wolf_forest", 5, 4, 4, {7, 15}, {-64, 319}, kOpen, kGrass},
            {"zombie", Category::Monster, "hostile_overworld", 100, 1, 4, {0, 7}, {-64, 319}, kAnywhere, {}},
        };
    }

    SpawnRules::SpawnRules() {
        for (const Entry& e : kEntries) {
            const auto biomes = BiomesTagged(e.biomes);
            for (size_t id = 0; id < byBiome.size(); ++id) {
                if (biomes.test(id)) {
                    byBiome[id].push_back(rules.size());
                }
            }
            rules.push_back({"minecraft:" + std::string(e.type), e.category, e.weight, e.minCount, e.maxCount,
                             e.brightness, e.heights, e.place.surface, e.place.underground, e.place.water,
                             e.ground});
        }
    }

    std::span<const size_t> SpawnRules::Candidates(int netBiome) const {
        if (netBiome < 0 || netBiome >= static_cast<int>(byBiome.size())) {
            return {};
        }
        return byBiome[static_cast<size_t>(netBiome)];
    }

    bool SpawnRules::Rule::Matches(const Context& ctx) const {
        return underwater == ctx.underwater && (ctx.surface ? onSurface : underground) &&
               (category != Category::Monster || ctx.difficulty != 0) &&
               brightness.Contains(ctx.brightness) && heights.Contains(ctx.y) &&
               (ground.empty() || std::ranges::find(ground, ctx.ground) != ground.end());
    }
}
