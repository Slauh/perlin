#pragma once
#include <algorithm>
#include <limits>

namespace perlin::server {
    struct BetaPortalSite {
        int x, y, z;
        int axis;
        bool platform;
    };

    // Prefer a full landing area, then a frame alone. The anchor is the
    // first interior block. Both the frame and the approach must be clear.
    inline BetaPortalSite FindBetaPortalSite(int x, int y, int z, int direction, auto air, auto ground) {
        BetaPortalSite best{x, std::clamp(y, 70, 118), z, 1, true};
        for (const int depth : {3, 1}) {
            const int sign = depth == 3 && (direction & 2) ? -1 : 1;
            const int dx = (direction & 1) ? sign : 0;
            const int dz = dx ? 0 : sign;
            const auto fits = [&](int u, int h, int v) {
                for (int d = 0; d < depth; ++d)
                    for (int w = -1; w <= 2; ++w) {
                        const int a = u + w * dx + d * dz, b = v + w * dz - d * dx;
                        if (!ground(a, h - 1, b))
                            return false;
                        for (int offset = 0; offset < 4; ++offset)
                            if (!air(a, h + offset, b))
                                return false;
                    }
                return true;
            };
            int distance = std::numeric_limits<int>::max();
            for (int u = x - 16; u <= x + 16; ++u)
                for (int v = z - 16; v <= z + 16; ++v) {
                    const int horizontal = (x - u) * (x - u) + (z - v) * (z - v);
                    if (horizontal >= distance)
                        continue;
                    for (int h = 127; h > 0; --h) {
                        if (!air(u, h, v))
                            continue;
                        while (h > 0 && air(u, h - 1, v))
                            --h;
                        const int score = horizontal + (h - y) * (h - y);
                        if (h > 0 && h <= 124 && score < distance && fits(u, h, v)) {
                            distance = score;
                            best = {u + std::min(dx, 0), h, v + std::min(dz, 0), dx ? 0 : 1, false};
                        }
                    }
                }
            if (!best.platform)
                break;
        }
        return best;
    }
}
