#pragma once
#include "world/actor/component/Velocity.hpp"

#include <algorithm>
#include <cmath>

namespace perlin::server::actor {
    // The strength of a push, in blocks per tick.
    struct Push {
        double across = 0, up = 0;
    };

    constexpr Push pushOf(double power) {
        return {power, power * 1.2};
    }

    // Sprinting is one level more, and each level of Knockback adds a little over one.
    constexpr Push bedrockExtraPush(bool sprinting, int enchantment) {
        const double level = 1.15 * enchantment + (sprinting ? 1 : 0);
        return {0.4 * level, 0.12 * level};
    }
    constexpr Push javaExtraPush(bool sprinting, int enchantment) {
        const double power = 0.5 * (enchantment + (sprinting ? 1 : 0));
        return {power, power};
    }

    inline void knockBack(Velocity& velocity, double awayX, double awayZ, Push push, double resistance) {
        constexpr double kMostLift = 0.4;
        const double kept = std::max(0.0, 1.0 - resistance);
        if (kept <= 0 || push.across <= 0) {
            return;
        }
        const double length = std::max(0.01, std::hypot(awayX, awayZ));
        velocity.x = velocity.x * 0.5 + awayX / length * push.across * kept;
        velocity.y = std::min(kMostLift, velocity.y * 0.5 + push.up * kept);
        velocity.z = velocity.z * 0.5 + awayZ / length * push.across * kept;
    }
}
