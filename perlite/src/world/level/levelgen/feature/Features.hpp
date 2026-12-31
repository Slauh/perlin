#pragma once
#include "world/level/levelgen/feature/RegionView.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace perlin::server::bedrock {
    // Each feature places itself at a position picked by its rule, drawing its shape from `random`.

    struct Ore {
        enum class Host { Legacy, Stone, Both, Paired };
        Ore(std::string_view name, int size, float discardWhenExposed = 0.0f, Host host = Host::Legacy);
        Host host;
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random) const;
        int size;
        float discard;
        BlockId stoneOre, deepslateOre;
        BlockKinds stone, deepslate;
    };
    // Only fractional chances use a random word.
    bool OreRequiresExposureCheck(MersenneTwister& random, double discardChance);

    struct Tree {
        Tree(std::string_view wood, int minHeight, int maxHeight, bool conifer = false);
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random) const;
        int minHeight, maxHeight;
        bool conifer;
        std::string species;
        bool bedrockShape = true;
        BlockId log, leaves, grass, dirt;
        BlockKinds soil, replaceable;
    };

    struct Flower {
        explicit Flower(std::string_view block);
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random) const;
        BlockId block;
    };

    // A disk of sediment on the floor of shallow or deep water.
    struct SedimentDisk {
        SedimentDisk(std::string_view block, int maxRadius, int depth);
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random) const;
        BlockId block;
        int maxRadius, depth;
        bool keepsGrass;
    };

    // Plants of one block, tried around the position.
    struct PlantPatch {
        enum class Soil : uint8_t { Any, Dry, Fertile };
        PlantPatch(BlockId block, int attempts, Soil soil);
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random) const;
        BlockId block;
        int attempts;
        Soil soil;
    };

    struct PumpkinPatch {
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random) const;
    };

    // Plants that stand on top of themselves.
    struct StackedPlant {
        StackedPlant(std::string_view block, int attempts, int minHeight, int heightRange, bool needsSoil);
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random) const;
        BlockId block;
        int attempts, minHeight, heightRange;
        bool needsSoil;
    };

    struct Kelp {
        Kelp();
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random, bool bedrockRule = false) const;
        std::array<BlockId, 26> byAge;
    };
    struct Seagrass {
        Seagrass();
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random, bool bedrockRule = false) const;
        BlockId single, lower, upper;
        float tallChance = 0.3f;
    };
    struct SeaPickles {
        SeaPickles();
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random) const;
        std::array<BlockId, 4> clusters;
    };

    // Trees, claws and mushrooms of coral in one of five colors.
    struct CoralReef {
        CoralReef();
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random) const;

    private:
        struct Growth;
        std::array<BlockId, 5> blocks;
        std::array<BlockId, 10> plants;                 // corals, then fans
        std::array<std::array<BlockId, 4>, 5> wallFans; // by color, then side of the block
        std::array<BlockId, 4> pickles;
    };

    struct HugeMushroom {
        HugeMushroom();
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random) const;
        BlockId brownCap, redCap, stem;
    };
    struct LeafLitter {
        LeafLitter();
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random) const;
        std::array<std::array<BlockId, 4>, 4> blocks; // by growth, then direction
    };
    struct MossVegetation {
        MossVegetation();
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random) const;
        BlockId moss, carpet, shortGrass, tallGrassLower, tallGrassUpper, azalea, floweringAzalea;
    };
    struct PointedDripstone {
        PointedDripstone();
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random) const;
        BlockId rock;
        std::array<std::array<BlockId, 3>, 2> spikes; // standing or hanging, then tip, frustum and base
        BlockKinds host;
    };

    // Overlapping balls around a few points, in layers, with a crack to the hollow inside.
    struct Geode {
        explicit Geode(bool java);
        void Place(RegionView& view, const IVec3& p, MersenneTwister& random) const;
        float roughness, largestWall;
        BlockId amethyst, budding, calcite, basalt;
        std::array<std::array<BlockId, 6>, 4> buds; // from the cluster to the small bud, then the side
    };

    struct WinterIce {
        bool patch;
        void Place(RegionView&, const IVec3&, MersenneTwister&) const;
    };
    struct ForestRock {
        void Place(RegionView&, const IVec3&, MersenneTwister&) const;
    };
    struct Spring {
        bool lava;
        void Place(RegionView&, const IVec3&, MersenneTwister&) const;
    };
    using Feature = std::variant<Ore, WinterIce, ForestRock, Tree, Flower, SedimentDisk, PlantPatch,
                                 PumpkinPatch, StackedPlant, Kelp, Seagrass, SeaPickles, CoralReef,
                                 HugeMushroom, LeafLitter, MossVegetation, PointedDripstone, Geode>;
}
