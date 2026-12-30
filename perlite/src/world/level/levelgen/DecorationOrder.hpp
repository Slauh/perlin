#pragma once
namespace perlin::server {
    // Sources on each of the four interleaved grids decorate together.
    template <class Apply> void ForDecorationSources(int x, int z, Apply apply) {
        for (int phase = 0; phase < 4; ++phase)
            for (int dx = -1; dx <= 1; ++dx)
                for (int dz = -1; dz <= 1; ++dz) {
                    const int a = (x + dx) & 1, b = (z + dz) & 1;
                    if ((2 * b + (a ^ b)) == phase)
                        apply(dx, dz);
                }
    }
}
