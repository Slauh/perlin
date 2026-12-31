#include "world/level/structure/kinds/Kinds.hpp"

#include <algorithm>
#include <cstdlib>

namespace perlin::server::structure {
    namespace {
        constexpr int floorLevel = 14;

        void ArchaeologyRoom(Blueprint& b, int x, int y, int z, bool flip) {
            constexpr int g = floorLevel;
            for (int i = 1; i <= 3; ++i)
                b.Set(12 + i, g - i, 17, "sandstone_stairs[weirdo_direction=1]");
            b.Fill(12, g, 17, 16, g, 17, "sand");
            b.Set(14, g - 1, 17, "sand");
            b.Set(15, g - 1, 17, flip ? "sand" : "sandstone");
            b.Set(16, g - 1, 17, flip ? "sandstone" : "sand");
            b.Set(15, g - 2, 17, "sand");
            b.Set(16, g - 3, 17, "sand");
            for (int h = g - 3; h < g; ++h)
                b.Fill(13, h, 10, 19, h, 16, h == g - 2 ? "chiseled_sandstone" : "cut_sandstone");

            bedrock::Xoroshiro rng(bedrock::BlockSeed(x + 16, y - 4, z + 13));
            struct Spot {
                int x, y, z;
            };
            std::vector<Spot> sand;
            for (int h = g - 3; h < g; ++h)
                for (int u = 14; u <= 18; ++u)
                    for (int v = 11; v <= 15; ++v)
                        sand.push_back({u, h, v});
            for (int u = 14; u <= 18; ++u)
                for (int v = 11; v <= 15; ++v)
                    b.Set(u, g, v, rng.NextInt(3) ? "sand" : "sandstone");
            b.Set(16, g - 4, 13, "blue_terracotta");
            for (int dx : {-1, 1})
                for (int dz : {-1, 1})
                    b.Set(16 + dx, g - 4, 13 + dz, "orange_terracotta");
            for (auto [dx, dz] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                for (int i : {2, 3})
                    b.Set(16 + i * dx, g - 4, 13 + i * dz, "orange_terracotta");
                for (int i : {3, 2}) {
                    sand.push_back({16 + 3 * dx, g - i, 13 + 3 * dz});
                    if (dz != 1)
                        b.Set(16 + 4 * dx, g - i, 13 + 4 * dz,
                              i == 3 ? "cut_sandstone" : "chiseled_sandstone");
                }
            }
            const int count = 5 + rng.NextInt(3);
            for (int i = 1; i < static_cast<int>(sand.size()); ++i)
                std::swap(sand[i], sand[rng.NextInt(i + 1)]);
            int index = 0;
            for (const auto& pos : sand) {
                const bool brushable = index++ < count;
                b.Set(pos.x, pos.y, pos.z, brushable ? "suspicious_sand" : "sand");
                if (brushable)
                    rng.NextLong();
            }
            const int u = 14 + rng.NextInt(5);
            b.Set(u, g, 11 + rng.NextInt(5), "suspicious_sand");
        }

        void BedrockPyramid(Start& start) {
            if (!start.CenterIn({"desert"}))
                return;
            const int x = start.chunkX * 16, z = start.chunkZ * 16;
            const int lowest = ScatteredHeight(start, 16, 16, true);
            auto population = start.PopulationRandom();
            const int y = lowest - population.NextInt(3);
            constexpr int g = floorLevel;
            Blueprint b("desert_pyramid", 21, g + 11, 21);
            b.Fill(0, g - 4, 0, 20, g, 20, "sandstone");
            for (int i = 1; i <= 9; ++i) {
                b.Fill(i, g + i, i, 20 - i, g + i, 20 - i, "sandstone");
                b.Fill(i + 1, g + i, i + 1, 19 - i, g + i, 19 - i, "air");
            }
            b.Hollow(8, g, 0, 12, g + 4, 4, "sandstone");
            b.Fill(9, g + 1, 0, 11, g + 3, 4, "air");
            b.Fill(9, g + 3, 1, 11, g + 3, 1, "cut_sandstone");
            b.Fill(8, g + 4, 0, 12, g + 5, 0, "cut_sandstone");
            b.Fill(9, g + 6, 0, 11, g + 6, 0, "cut_sandstone");
            b.Fill(9, g + 5, 0, 11, g + 5, 0, "orange_terracotta");
            b.Set(10, g + 5, 0, "chiseled_sandstone");
            b.Fill(5, g + 4, 5, 15, g + 4, 15, "sandstone");
            b.Fill(9, g + 4, 9, 11, g + 4, 11, "air");
            for (int side : {-1, 1}) {
                const auto u = [side](int left) {
                    return side < 0 ? left : 20 - left;
                };
                const int t = u(2);
                b.Hollow(t - 2, g, 0, t + 2, g + 9, 4, "sandstone");
                b.Fill(t - 1, g + 10, 1, t + 1, g + 10, 3, "sandstone");
                b.Set(t, g + 10, 0, "sandstone_stairs[weirdo_direction=3]");
                b.Set(t, g + 10, 4, "sandstone_stairs[weirdo_direction=2]");
                b.Set(t - 2, g + 10, 2, "sandstone_stairs[weirdo_direction=0]");
                b.Set(t + 2, g + 10, 2, "sandstone_stairs[weirdo_direction=1]");
                constexpr std::string_view pattern[] = {"COC", "COC", "OHO", "COC", "OHO", "OOO", "CCC"};
                for (int row = 0; row < 7; ++row)
                    for (int j = 0; j < 3; ++j) {
                        const char key = pattern[row][j];
                        const auto state = key == 'O'   ? "orange_terracotta"
                                           : key == 'H' ? "chiseled_sandstone"
                                                        : "cut_sandstone";
                        b.Set(t + j - 1, g + 2 + row, 0, state);
                        b.Set(u(0), g + 2 + row, j + 1, state);
                    }
                b.Fill(u(9), g + 1, 1, u(9), g + 2, 1, "cut_sandstone");
                b.Hollow(u(6) - 2, g + 1, 1, u(6) + 2, g + 3, 3, "sandstone");
                b.Fill(u(6) - 2, g + 1, 2, u(6) + 2, g + 2, 2, "air");
                for (int v : {8, 12})
                    b.Fill(u(8), g + 1, v, u(8), g + 3, v, "cut_sandstone");
                b.Fill(u(6), g + 7, 9, u(6), g + 7, 11, "sandstone");
                b.Fill(u(5), g + 5, 9, u(5), g + 7, 11, "cut_sandstone");
                b.Fill(u(5), g + 5, 10, u(5), g + 6, 10, "air");
                b.Set(u(6), g + 6, 10, "air");
                b.Fill(u(1), g + 1, 3, u(1), g + 2, 3, "sandstone");
                b.Fill(t, g + 1, 3, t, g + 2, 3, "sandstone");
                b.Set(u(1), g + 1, 2, "sandstone_stairs");
                b.Set(u(1), g + 2, 2, "sandstone_slab");
                b.Set(t, g + 1, 2,
                      side < 0 ? "sandstone_stairs[weirdo_direction=1]"
                               : "sandstone_stairs[weirdo_direction=0]");
                for (int i = 1; i <= 4; ++i)
                    b.Fill(u(i), g + 1, 5, u(i), g + 4, 11, "sandstone");
                b.Fill(t, g + 4, 4, t, g + 6, 4, "air");
                b.Set(t, g + 4, 5, "sandstone_stairs[weirdo_direction=3]");
                b.Set(t, g + 3, 4, "sandstone_stairs[weirdo_direction=3]");
                b.Fill(u(4), g + 3, 5, u(4), g + 3, side < 0 ? 18 : 17, "sandstone");
                for (int i : {3, 4})
                    b.Fill(u(i), g + 1, 5, u(i), g + 2, 16, "air");
                for (int v = 5; v <= 17; v += 2) {
                    b.Set(u(4), g + 1, v, "cut_sandstone");
                    b.Set(u(4), g + 2, v, "chiseled_sandstone");
                }
                for (int i : {2, 3}) {
                    b.Set(10 + side * i, g, 10, "orange_terracotta");
                    b.Set(10, g, 10 + side * i, "orange_terracotta");
                }
                for (int dz : {-1, 1})
                    b.Set(10 + side, g, 10 + dz, "orange_terracotta");
            }
            b.Set(10, g, 10, "blue_terracotta");
            b.Fill(8, 0, 8, 12, 5, 12, "cut_sandstone");
            b.Fill(8, 4, 8, 12, 4, 12, "chiseled_sandstone");
            b.Fill(8, 6, 8, 12, g - 1, 12, "sandstone");
            b.Fill(9, 3, 9, 11, g - 1, 11, "air");
            b.Fill(9, 1, 9, 11, 1, 11, "tnt");
            b.Set(10, 3, 10, "stone_pressure_plate");
            for (int side : {-1, 1}) {
                b.Set(10 + 2 * side, 4, 10, "air");
                b.Set(10, 4, 10 + 2 * side, "air");
                b.Set(10 + 3 * side, 3, 10, "cut_sandstone");
                b.Set(10, 3, 10 + 3 * side, "cut_sandstone");
                b.Set(10 + 3 * side, 4, 10, "chiseled_sandstone");
                b.Set(10, 4, 10 + 3 * side, "chiseled_sandstone");
                b.Chest(10 + 2 * side, 3, 10, side < 0 ? "east" : "west", "chests/desert_pyramid");
                b.Chest(10, 3, 10 + 2 * side, side < 0 ? "south" : "north", "chests/desert_pyramid");
            }
            ArchaeologyRoom(b, x, y, z, population.NextBoolean());
            start.Add(std::move(b), 0, x, y - g, z);
            if (!start.pieces.empty())
                start.pieces.back().sandstoneFrom = y - 5;
        }
    }

    void BuildDesertPyramid(Start& start) {
        if (start.world.bedrockProfile)
            return BedrockPyramid(start);
        const int x = start.chunkX * 16, z = start.chunkZ * 16;
        const auto& surface = start.world.surface;
        const int ground = surface(x + 10, z + 10);
        if (!start.world.BiomeIn(x + 10, ground, z + 10, {"desert"})) {
            return;
        }
        Blueprint b("desert_pyramid", 21, 27, 21);
        const int g = 12; // the ground floor
        int lowest = ground;
        for (int dx = 0; dx <= 20; dx += 4) {
            for (int dz = 0; dz <= 20; dz += 4) {
                lowest = std::min(lowest, surface(x + dx, z + dz));
            }
        }
        const int floorY = lowest - start.random.NextInt(3);
        b.Fill(0, g - 4, 0, 20, g - 1, 20, "sandstone");
        // The hidden chamber: four chests, and TNT under the pressure plate.
        b.Fill(7, 0, 7, 13, g - 1, 13, "sandstone");
        b.Fill(8, 2, 8, 12, 5, 12, "air");
        b.Fill(9, 1, 9, 11, 1, 11, "tnt");
        b.Set(10, 2, 10, "stone_pressure_plate");
        b.Chest(10, 2, 8, "south", "chests/desert_pyramid");
        b.Chest(10, 2, 12, "north", "chests/desert_pyramid");
        b.Chest(8, 2, 10, "east", "chests/desert_pyramid");
        b.Chest(12, 2, 10, "west", "chests/desert_pyramid");
        for (const int c : {8, 12}) {
            b.Fill(c, 2, c, c, 5, c, "cut_sandstone");
        }
        b.Fill(10, 6, 10, 10, g - 1, 10, "air");
        // The pyramid: stepped layers, hollow inside.
        for (int k = 0; k <= 9; ++k) {
            const int y = g + k;
            b.Fill(k, y, k, 20 - k, y, 20 - k, "sandstone");
            if (k < 8) {
                b.Fill(k + 1, y, k + 1, 19 - k, y, 19 - k, k == 0 ? "sandstone" : "air");
            }
        }
        b.Fill(1, g, 1, 19, g, 19, "sandstone");
        for (int dx = -2; dx <= 2; ++dx) {
            for (int dz = -2; dz <= 2; ++dz) {
                if (std::abs(dx) == 2 || std::abs(dz) == 2 || (dx == 0) != (dz == 0)) {
                    b.Set(10 + dx, g, 10 + dz, "orange_terracotta");
                }
            }
        }
        b.Set(10, g, 10, "blue_terracotta");
        // The two front towers and the entrance between them.
        for (const int tx : {0, 16}) {
            b.Hollow(tx, g, 0, tx + 4, g + 9, 4, "sandstone");
            for (int y = g + 2; y <= g + 8; y += 3) {
                b.Fill(tx, y, 0, tx + 4, y, 0, "orange_terracotta");
            }
            b.Fill(tx + 1, g + 10, 1, tx + 3, g + 10, 3, "cut_sandstone");
            b.Fill(tx + 2, g + 1, 4, tx + 2, g + 3, 4, "air");
        }
        b.Fill(8, g + 1, 0, 12, g + 4, 0, "sandstone");
        b.Fill(9, g + 1, 0, 11, g + 3, 1, "air");
        b.Fill(9, g + 5, 0, 11, g + 5, 0, "chiseled_sandstone");
        const int turns = start.random.NextInt(4);
        const auto [ox, oz] = Turned(turns, 10, 10);
        start.Add(std::move(b), turns, x + 10 - ox, floorY - g, z + 10 - oz);
        if (!start.pieces.empty()) {
            start.pieces.back().sandstoneFrom = floorY - 5;
        }
    }
}
