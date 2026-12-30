#pragma once

namespace perlin::server::flowDepth {
    constexpr unsigned closedFaces(bool upper, int stairDirection = -1) {
        const unsigned vertical = upper ? 2u : 1u;
        return stairDirection < 0 ? vertical : vertical | (1u << (5 - (stairDirection & 3)));
    }

    constexpr int falling(int depth) {
        return depth | 8;
    }

    constexpr int settled(int shallowest, int loss, int above, int sources, bool supportedWater) {
        if (supportedWater && sources + (above == 0) >= 2)
            return 0;
        if (above >= 0)
            return falling(above);
        return shallowest + loss < 8 ? shallowest + loss : -1;
    }

    constexpr int slopeStart(int depth) {
        return depth >= 5 && depth < 8 ? depth - 3 : 1;
    }

    constexpr int horizontal(int depth, int loss) {
        return depth >= 8 ? 1 : depth + loss;
    }
}
