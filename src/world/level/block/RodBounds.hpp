#pragma once
#include <array>

namespace perlin {
    // Local origin followed by extent. Opposite tips share a collision axis.
    constexpr std::array<float, 6> EndRodBounds(int direction) {
        if (direction == 2 || direction == 3)
            return {0.4f, 0.4f, 0, 0.2f, 0.2f, 1};
        if (direction == 4 || direction == 5)
            return {0, 0.4f, 0.4f, 1, 0.2f, 0.2f};
        return {0.4f, 0, 0.4f, 0.2f, 1, 0.2f};
    }
}
