#pragma once
#include <optional>
#include <cstdint>
#include "world/inventory/Inventory.hpp"

namespace perlin::server::player {
    // What the player struck with last. The loot of a kill depends on it.
    struct LastWeapon {
        ItemStack item;
        std::optional<uint64_t> lastStrike;
    };
}
