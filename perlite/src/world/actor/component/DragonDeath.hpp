#pragma once

namespace perlin::server::actor {
    struct DragonDeath {
        int ticks = 0, flightTicks = 0;
        bool atPodium = false;
    };
}
