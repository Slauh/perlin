#pragma once
#include <glm/glm.hpp>

namespace perlin::interaction {
    // The break that the server counts. It stays after the block is gone, until the player stops or moves on.
    struct ReportedBreak {
        glm::ivec3 cell{};
        int percent = 0;
    };
}
