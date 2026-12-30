#pragma once
#include <optional>

namespace perlin::movement {
    // Set by a mod.
    struct MovementScale {
        float gravity = 1, jump = 1;
        std::optional<float> slipperiness{}; // of ordinary ground
    };
}
