#include "world/level/levelgen/beta/NetherFeatures.hpp"
#include <fstream>
#include <iostream>
using namespace perlin::server::beta;
int main(int argc, char** argv) {
    if (argc != 3 && argc != 4)
        return 2;
    const int64_t seed = std::stoll(argv[2]);
    BetaTerrain terrain(seed);
    std::ifstream input(argv[1], std::ios::binary);
    std::vector<Blocks> columns(121);
    auto column = [&](int x, int z) -> Blocks& {
        return columns.at((x + 5) * 11 + z + 5);
    };
    for (int x = -5; x <= 5; ++x)
        for (int z = -5; z <= 5; ++z) {
            terrain.Nether(x, z, column(x, z));
            Carve(seed, x, z, column(x, z), true);
        }
    auto ordered = columns;
    int misses = 0;
    for (int x = -5; x < 5; ++x)
        for (int z = -5; z < 5; ++z) {
            Blocks expected{};
            const auto& actual = column(x, z);
            if (!input.read(reinterpret_cast<char*>(expected.data()), expected.size()))
                return 2;
            for (size_t i = 0; i < actual.size(); ++i)
                if (actual[i] != expected[i]) {
                    if (misses++ < 5)
                        std::cerr << x << " " << z << " " << i << " " << int(actual[i]) << " vs "
                                  << int(expected[i]) << "\n";
                }
            if (argc == 4) {
                std::vector<uint8_t> reference(32 * 32 * 128);
                if (!input.read(reinterpret_cast<char*>(reference.data()), reference.size()))
                    return 2;
                auto cell = [&](int u, int h, int v) -> uint8_t& {
                    return ordered.at((x + 5 + u / 16) * 11 + z + 5 + v / 16)[Index(u & 15, h, v & 15)];
                };
                PopulateNetherOrigin(
                    x, z,
                    [&](int u, int h, int v) {
                        return unsigned(h) < 128 ? int(cell(u, h, v)) : 0;
                    },
                    [&](int u, int h, int v, int id) {
                        cell(u, h, v) = id;
                    });
                for (int u = 0; u < 32; ++u)
                    for (int v = 0; v < 32; ++v)
                        for (int h = 0; h < 128; ++h)
                            if (cell(u, h, v) != reference[(u * 32 + v) * 128 + h])
                                ++misses;
                if (x >= -3 && z >= -3) {
                    Blocks live = actual;
                    DecorateNether(
                        x, z,
                        [&](int u, int h, int v) {
                            return column(x + (u >> 4), z + (v >> 4))[Index(u & 15, h, v & 15)];
                        },
                        [&](int u, int h, int v, int id) {
                            live[Index(u, h, v)] = id;
                        });
                    for (size_t i = 0; i < live.size(); ++i)
                        if (live[i] != ordered[(x + 5) * 11 + z + 5][i]) {
                            if (misses++ < 8)
                                std::cerr << "Live Nether difference at " << x << "," << z << " cell " << i
                                          << "\n";
                        }
                }
            }
        }
    std::cout << misses << " mismatched Nether blocks\n";
    return misses != 0;
}
