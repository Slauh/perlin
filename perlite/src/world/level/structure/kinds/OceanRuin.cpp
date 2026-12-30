#include "world/level/structure/kinds/Kinds.hpp"

namespace perlin::server::structure {
    void BuildOceanRuin(Start& start) {
        if (!start.CenterIn({"ocean", "deep_ocean", "cold_ocean", "deep_cold_ocean", "lukewarm_ocean",
                             "deep_lukewarm_ocean", "warm_ocean", "frozen_ocean", "deep_frozen_ocean"})) {
            return;
        }
        if (start.world.bedrockProfile) {
            auto random = start.PopulationRandom();
            const int x = start.CenterX(), z = start.CenterZ();
            const bool warm = start.CenterIn({"warm_ocean", "lukewarm_ocean", "deep_lukewarm_ocean"});
            const auto number = std::to_string(1 + random.NextInt(8));
            const auto path = warm ? "ruin/ruin_warm" + number : "ruin/ruin" + number + "_brick";
            if (PlaceModel(start, path, x, start.world.ground(x, z) - 1, z, random.NextInt(4), false, false))
                return;
        }
        Blueprint b("ocean_ruin", 9, 6, 9);
        b.Hollow(0, 0, 0, 8, 4, 8, "stone_bricks", "water");
        for (int x = 1; x < 8; x += 2) {
            b.Fill(x, 3, 0, x, 4, 0, "water");
        }
        b.Chest(2, 1, 2, "south", "chests/underwater_ruin_small");
        const int x = start.CenterX(), z = start.CenterZ();
        start.Add(std::move(b), 0, x - 4, start.world.ground(x, z) - 1, z - 4);
    }
}
