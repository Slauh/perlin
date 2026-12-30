#pragma once

#include <array>
#include <cmath>
#include <limits>
#include <optional>

namespace perlin::server::theend {
    using GatewayPoint = std::array<int, 3>;

    // Travel along a single-precision heading. Each probe costs at most one
    // density query, and the caller can spread the search over multiple ticks.
    struct GatewayRoute {
        float dx = 0, dz = 0, x = 0, z = 0;
        int inward = 0, outward = 0;

        explicit GatewayRoute(int gx, int gz) {
            const float a = float(gx), b = float(gz);
            if (const float length = std::sqrt(a * a + b * b); length > 0) {
                dx = a / length;
                dz = b / length;
                x = dx * 1024;
                z = dz * 1024;
            }
        }
        int X() const { return static_cast<int>(std::floor(x)); }
        int Z() const { return static_cast<int>(std::floor(z)); }

        template<class Land>
        bool Advance(Land land) {
            if ((dx == 0 && dz == 0) || outward == 16)
                return true;
            if (land(X() >> 4, Z() >> 4)) {
                if (inward == 16 || outward)
                    return true;
                ++inward;
                x -= dx * 16;
                z -= dz * 16;
            } else {
                ++outward;
                x += dx * 16;
                z += dz * 16;
            }
            return outward == 16;
        }
    };

    enum class Ground { Air, Plant, Liquid, Stone, Solid, Bedrock, Gateway, Hazard };

    template<class Sample>
    std::optional<GatewayPoint> GatewaySpot(GatewayPoint center, int radius, bool requireStone, Sample at,
                                             bool elevated = false) {
        using enum Ground;
        const auto solid = [](Ground g) { return g == Solid || g == Stone || g == Bedrock; };
        const auto clear = [](Ground g) { return g == Air || g == Plant; };
        const auto top = [&](int x, int y, int z) {
            while (y >= 0 && solid(at(x, y, z)))
                --y;
            while (y >= 0 && !solid(at(x, y, z)))
                --y;
            return y;
        };
        std::optional<GatewayPoint> best;
        int distance = std::numeric_limits<int>::max();
        bool supported = false;
        const auto squared = [](int d) { return d * d; };
        const auto check = [&](int dx, int dz) {
            const int horizontal = squared(2 * dx - 1) + squared(2 * dz - 1);
            if (supported && horizontal >= distance)
                return;
            const int x = center[0] + dx, z = center[2] + dz;
            int y = top(x, 127, z);
            if (y < 0)
                return;
            const Ground block = at(x, y, z);
            const bool frame = block == Bedrock && y >= 3 && at(x, y - 2, z) == Gateway;
            if (frame)
                y = top(x, y - 3, z);
            else if (block == Bedrock || (requireStone && block != Stone))
                return;
            if (y < 0 || !clear(at(x, y + 1, z)) || !clear(at(x, y + 2, z)) ||
                (elevated && !clear(at(x, y + 3, z))))
                return;
            bool firm = requireStone || frame;
            for (int a = -1; firm && a <= 1; ++a)
                for (int b = -1; firm && b <= 1; ++b)
                    if (a || b)
                        firm = at(x + a, y, z + b) != Air;
            const int d = horizontal + squared(2 * (y - center[1]) - 1);
            // Keep the original x-major tie break even when probing the frame first.
            const bool earlier = best && (x < (*best)[0] || (x == (*best)[0] && z < (*best)[2]));
            if (firm != supported ? firm : (d < distance || (d == distance && earlier))) {
                distance = d;
                supported = firm;
                best = GatewayPoint{x, y, z};
            }
        };
        // A supported landing under the frame bounds the search immediately.
        check(0, 0);
        for (int dx = -radius; dx <= radius; ++dx)
            for (int dz = -radius; dz <= radius; ++dz)
                if (dx || dz)
                    check(dx, dz);
        return best;
    }
}
