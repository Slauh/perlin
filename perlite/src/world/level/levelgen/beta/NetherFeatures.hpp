#pragma once
#include "BetaTerrain.hpp"
#include <vector>

namespace perlin::server::beta {
    inline Random NetherDecorationRandom(int x, int z) {
        // Replay the surface draws without resampling the density lattice.
        Random random(
            bedrock::WrapAdd(bedrock::WrapMul(x, 341873128712LL), bedrock::WrapMul(z, 132897987541LL)));
        for (int i = 0; i < 256; ++i) {
            for (int draw = 0; draw < 3; ++draw)
                random.NextDouble();
            for (int y = 127; y >= 0; --y)
                if (y < 127 - random.NextInt(5))
                    random.NextInt(5);
        }
        return random;
    }

    // An origin at (0,0) decorates the four columns in its positive quadrant.
    void PopulateNether(Random random, auto get, auto set) {
        constexpr int neighbors[][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}, {0, -1, 0}, {0, 1, 0}};
        auto count = [&](int x, int y, int z, int id, int limit) {
            int total = 0;
            for (int i = 0; i < limit; ++i) {
                auto [dx, dy, dz] = neighbors[i];
                total += get(x + dx, y + dy, z + dz) == id;
            }
            return total;
        };
        auto scatter = [&](int bound) {
            const int a = random.NextInt(bound);
            return a - random.NextInt(bound);
        };
        auto origins = [&](int attempts, bool full, auto place) {
            for (int i = 0; i < attempts; ++i) {
                int x = 8 + random.NextInt(16);
                int y = full ? random.NextInt(128) : 4 + random.NextInt(120);
                int z = 8 + random.NextInt(16);
                place(x, y, z);
            }
        };
        origins(8, false, [&](int x, int y, int z) {
            if (get(x, y + 1, z) == 87 && (!get(x, y, z) || get(x, y, z) == 87) &&
                count(x, y, z, 87, 5) == 4 && count(x, y, z, 0, 5) == 1) {
                // The generator immediately ticks the spring into its sole opening.
                set(x, y, z, 11);
                for (int i = 0; i < 5; ++i) {
                    const auto [dx, dy, dz] = neighbors[i];
                    if (!get(x + dx, y + dy, z + dz))
                        set(x + dx, y + dy, z + dz, 10);
                }
            }
        });
        auto patch = [&](int id) {
            return [&, id](int x, int y, int z) {
                for (int i = 0; i < 64; ++i) {
                    const int u = x + scatter(8), h = y + scatter(4), v = z + scatter(8);
                    if (h <= 0 || h >= 128 || get(u, h, v))
                        continue;
                    const int floor = get(u, h - 1, v);
                    if (floor == 87 ||
                        (id != 51 && (floor == 7 || floor == 89 || floor == 88 || floor == 13)))
                        set(u, h, v, id);
                }
            };
        };
        origins(1 + random.NextInt(random.NextInt(10) + 1), false, patch(51));
        auto glow = [&](int x, int y, int z) {
            if (get(x, y, z) || get(x, y + 1, z) != 87)
                return;
            set(x, y, z, 89);
            for (int i = 0; i < 1500; ++i) {
                const int u = x + scatter(8), h = y - random.NextInt(12), v = z + scatter(8);
                if (h >= 0 && !get(u, h, v) && count(u, h, v, 89, 6) == 1)
                    set(u, h, v, 89);
            }
        };
        origins(random.NextInt(random.NextInt(10) + 1), false, glow);
        origins(10, true, glow);
        for (int id : {39, 40}) {
            random.NextInt(1);
            origins(1, true, patch(id));
        }
    }

    // In an x-major load sweep, generating the southeast chunk completes a
    // 2x2 square. Population inherits that chunk's post-surface random state.
    void PopulateNetherOrigin(int x, int z, auto get, auto set) {
        PopulateNether(NetherDecorationRandom(x + 1, z + 1), get, set);
    }

    // Replay the four contributing origins and a one-origin halo. Share the
    // overlay so a patch from an earlier origin can block a later attempt.
    void DecorateNether(int cx, int cz, auto read, auto write) {
        constexpr int side = 64;
        std::vector<uint8_t> overlay(side * side * 128, 255);
        auto at = [&](int x, int y, int z) -> uint8_t& {
            return overlay[((x + 32) * side + z + 32) * 128 + y];
        };
        for (int dx = -2; dx <= 0; ++dx)
            for (int dz = -2; dz <= 0; ++dz) {
                auto get = [&](int u, int y, int v) -> int {
                    if (unsigned(y) >= 128)
                        return 0;
                    const int x = dx * 16 + u, z = dz * 16 + v;
                    auto& id = at(x, y, z);
                    if (id == 255)
                        id = read(x, y, z);
                    return id;
                };
                auto set = [&](int u, int y, int v, int id) {
                    const int x = dx * 16 + u, z = dz * 16 + v;
                    at(x, y, z) = id;
                    if (unsigned(x) < 16 && unsigned(z) < 16)
                        write(x, y, z, id);
                };
                PopulateNetherOrigin(cx + dx, cz + dz, get, set);
            }
    }
}
