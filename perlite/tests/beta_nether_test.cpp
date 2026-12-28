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
                std::vector<uint8_t> grid(32 * 32 * 128), reference(grid.size());
                if (!input.read(reinterpret_cast<char*>(reference.data()), reference.size()))
                    return 2;
                for (int i = 0; i < 32; ++i)
                    for (int j = 0; j < 32; ++j)
                        std::copy_n(column(x + i / 16, z + j / 16).begin() + Index(i & 15, 0, j & 15), 128,
                                    grid.begin() + (i * 32 + j) * 128);
                auto get = [&](int u, int h, int v) {
                    return unsigned(h) < 128 ? int(grid[(u * 32 + v) * 128 + h]) : 0;
                };
                auto set = [&](int u, int h, int v, int id) {
                    grid.at((u * 32 + v) * 128 + h) = id;
                };
                PopulateNether(NetherDecorationRandom(x, z), get, set);
                for (size_t i = 0; i < grid.size(); ++i)
                    if (grid[i] != reference[i]) {
                        if (misses++ < 8)
                            std::cerr << x << " " << z << " " << i << " feature " << int(grid[i]) << " vs "
                                      << int(reference[i]) << "\n";
                    }
            }
        }
    std::cout << misses << " mismatched Nether blocks\n";
    return misses != 0;
}
