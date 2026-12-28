#pragma once
#include "client/systems/actor/ProjectileMotion.hpp"

#include <cstdint>

namespace perlin::entity {
    struct Projectile {
        motion::ProjectileProfile profile;
        bool arrow = false, sticks = false;
        bool heardFromServer = false, motionFresh = false;
        bool streamed = false; // the server sends its position about every tick
        glm::dvec3 correction{0.0}, lastServer{0.0};
        glm::dvec3 fitFrom{0.0}; // the server position fitTicks before the latest samples
        int fitTicks = 0;
        int ticksSinceServer = 0, motionAge = 0;
        uint32_t waterTicks = 0;
    };
}
