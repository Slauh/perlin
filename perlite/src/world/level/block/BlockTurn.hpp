#pragma once
#include <cstdint>

namespace perlin::server {
    // The block as it looks when its surroundings are turned clockwise by quarters, seen from above.
    // Blocks that look the same from every side stay as they are.
    uint16_t TurnBlock(uint16_t block, int quarters);
}
