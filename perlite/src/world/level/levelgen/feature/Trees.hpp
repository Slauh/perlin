#pragma once
#include "world/level/levelgen/bedrock/Random.hpp"
#include "world/level/levelgen/feature/BlockEditor.hpp"

#include <cstdint>
#include <optional>

namespace perlin::server::bedrock {
    enum class TreeKind : uint8_t {
        Oak,
        OakWithVines,
        FancyOak,
        SwampOak,
        FallenOak,
        Birch,
        TallBirch,
        FallenBirch,
        FallenTallBirch,
        Spruce,
        SpruceWithVines,
        MountainSpruce,
        GiantSpruce,
        FallenSpruce,
        Pine,
        MountainPine,
        GiantPine,
        Jungle,
        PlantedJungle,
        PlantedJungleWithVines,
        JungleBush,
        GiantJungle,
        FallenJungle,
        Acacia,
        Cherry,
        DarkOak,
        DarkOakWithVines,
        PaleOak,
        Mangrove,
        TallMangrove,
        RedPoplar,
        OrangePoplar,
        YellowPoplar,
        FallenPoplar,
    };

    // Grows a tree on the ground below `at`. Returns the block above a plain trunk or `at` for the others,
    // and nothing when there is no room.
    std::optional<IVec3> GrowTree(TreeKind kind, BlockEditor& world, const IVec3& at,
                                  MersenneTwister& random);
}
