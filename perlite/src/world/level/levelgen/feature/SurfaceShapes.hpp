#pragma once
#include "world/level/levelgen/bedrock/Random.hpp"
#include <algorithm>
#include <cmath>

namespace perlin::server::bedrock {
    // Visit offsets in draw order. Roots stop at the first non-replaceable cell.
    template <class Write> void BuildIceSpike(MersenneTwister& random, int ground, int sea, Write write) {
        int base = ground + random.NextInt(4);
        const int height = 7 + random.NextInt(4);
        const int width = height / 4 + random.NextInt(2);
        if (width >= 2 && random.NextInt(60) == 0)
            base += 10 + random.NextInt(30);
        for (int layer = 0; layer < height; ++layer) {
            const float radius = width * (1.f - float(layer) / height);
            const int edge = int(std::ceil(radius));
            for (int x = -edge; x <= edge; ++x) {
                for (int z = -edge; z <= edge; ++z) {
                    const float u = std::abs(x) - .25f, v = std::abs(z) - .25f;
                    if ((x || z) && u * u + v * v > radius * radius)
                        continue;
                    if (std::max(std::abs(x), std::abs(z)) == edge && random.NextFloat() > .75f)
                        continue;
                    write(x, base + layer, z, false);
                    if (layer && edge >= 2)
                        write(x, base - layer, z, false);
                }
            }
        }
        const int spread = width > 1 ? 1 : 0;
        for (int x = -spread; x <= spread; ++x) {
            for (int z = -spread; z <= spread; ++z) {
                int run = x && z ? random.NextInt(5) : 50;
                for (int y = base - 1; y > sea - 13 && write(x, y, z, true); --y) {
                    if (--run <= 0) {
                        y -= 1 + random.NextInt(5);
                        run = random.NextInt(5);
                    }
                }
            }
        }
    }

    template <class Write> void BuildForestRock(MersenneTwister& random, Write write) {
        int x = 0, y = 0, z = 0;
        for (int ball = 0; ball < 3; ++ball) {
            const int a = random.NextInt(2), b = random.NextInt(2), c = random.NextInt(2);
            // For unit radii only the centre, faces and possibly edges fit.
            const int limit = a + b + c == 3 ? 2 : a + b + c == 2 ? 1 : 0;
            for (int i = -a; i <= a; ++i)
                for (int j = -b; j <= b; ++j)
                    for (int k = -c; k <= c; ++k)
                        if (i * i + j * j + k * k <= limit)
                            write(x + i, y + j, z + k);
            x += random.NextInt(2) - 1;
            y -= random.NextInt(2);
            z += random.NextInt(2) - 1;
        }
    }
}
