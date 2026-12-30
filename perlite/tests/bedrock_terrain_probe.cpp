// Compact input for the fixture runner. No client, resource pack or game process needed.
#include "world/level/end/EndGen.hpp"
#include "world/level/end/EndIsland.hpp"
#include "world/level/levelgen/end/EndDensity.hpp"
#include "world/level/levelgen/nether/NetherNoise.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>

using namespace perlin::server;

static_assert(theend::gatewayIslandSeed(0, 75, 0) == 4216902448u);
static_assert(theend::gatewayIslandSeed(96, 75, 0) == 4216419198u);
static_assert(theend::gatewayIslandSeed(1000, 75, -500) == 4212708869u);
static_assert(theend::gatewayIslandSeed(-1017, 75, 300) == 4204537382u);

static void endStone(int64_t seed, int cx, int cz) {
    const theend::Density density(seed);
    const auto field = density.Islands(cx - 2, cz - 2, cx + 1, cz + 1);
    std::array<float, 16 * 16 * theend::kTerrainHeight> cells;
    density.Fill(cx, cz, field, cells);
    if (density.HasLand(cx, cz) != std::ranges::any_of(cells, [](float d) { return d > 0; }))
        throw std::logic_error("Gateway land query disagrees with generated density");
    const auto key = static_cast<uint32_t>(seed);
    const auto factors = bedrock::LargeFeatureMultipliers(key);
    for (int z = cz - 2; z <= cz + 1; ++z)
        for (int x = cx - 2; x <= cx + 1; ++x) {
            if (int64_t(x) * x + int64_t(z) * z <= 4096)
                continue;
            bedrock::MersenneTwister random(bedrock::DecorationSeed(key, factors, x, z));
            random.Skip(1);
            theend::scatterIsland(random, field.Height(x * 2 + 1, z * 2 + 1), x * 16, z * 16,
                                 [&](int a, int y, int b) {
                if ((a >> 4) == cx && (b >> 4) == cz)
                    cells[((a & 15) * 16 + (b & 15)) * 128 + y] = 1;
            });
        }
    // Mask out terrain replaced by the obsidian pillar cores.
    for (const auto& spike : theend::Spikes(seed))
        for (int x = 0; x < 16; ++x)
            for (int z = 0; z < 16; ++z) {
                const int dx = cx * 16 + x - spike.x, dz = cz * 16 + z - spike.z;
                if (dx * dx + dz * dz <= spike.radius * spike.radius + 1)
                    std::fill_n(cells.begin() + (x * 16 + z) * 128, spike.height, -1.f);
            }
    for (float value : cells)
        std::cout.put(value > 0 ? '1' : '0');
}

int main() {
    char kind;
    int64_t seed;
    int x, z;
    while (std::cin >> kind >> seed >> x >> z) {
        if (kind == 'E') {
            endStone(seed, x, z);
        } else if (kind == 'N') {
            const nether::Climate climate(seed);
            const auto grid = climate.Biomes(x, z);
            for (int i = 0; i < 16; ++i)
                for (int j = 0; j < 16; ++j)
                    if (grid.At(i, j) != climate.AtBlock(x * 16 + i, z * 16 + j))
                        return 3;
            for (int i = 0; i < 16; ++i)
                for (int j = 0; j < 16; ++j)
                    std::cout.put(char('0' + int(grid.At(i, j))));
        } else {
            return 2;
        }
        std::cout.put('\n');
    }
}
