#pragma once

namespace perlin {
    constexpr unsigned NextCullGrace(unsigned previous, bool spectator, bool insideBlock) {
        if (!spectator)
            return 0;
        if (insideBlock)
            return 3;
        return previous ? previous - 1 : 0;
    }
}
