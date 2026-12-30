#pragma once

namespace perlin::server::actor::spawnDistance {
    constexpr int outer(unsigned tickDistance) {
        return tickDistance <= 4 ? 44 : 128;
    }

    constexpr bool allowed(double squared, unsigned tickDistance) {
        const int limit = outer(tickDistance);
        return squared >= 24 * 24 && squared <= limit * limit;
    }

    template<class Roll>
    bool despawn(double squared, unsigned tickDistance, int& idle, Roll roll) {
        if (squared <= 32 * 32) {
            idle = 0;
            return false;
        }
        const int limit = outer(tickDistance);
        if (squared > limit * limit)
            return true;
        if (idle < 600)
            ++idle;
        return idle >= 600 && roll(800);
    }
}
