#include "world/level/GeneratorProfile.hpp"
#include "world/level/levelgen/DecorationPlan.hpp"
#include "world/level/levelgen/beta/BetaTerrain.hpp"
#include "world/level/levelgen/beta/BetaPopulation.hpp"
#include <iostream>
#include "server/Config.hpp"

using namespace perlin;
using namespace perlin::server;
using namespace perlin::worldgen;

static_assert(kGenerators.size() == 3);
static_assert(FindGenerator("flat") == FindGenerator("bedrock"));
static_assert(FindGenerator("unknown") == nullptr);
static_assert(FindGenerator("vanilla") == FindGenerator("bedrock"));
static_assert(!FindGenerator("beta-1.7.3")->rules.hunger);
static_assert(!FindGenerator("beta-1.7.3")->rules.sprint);
static_assert(FindGenerator("beta-1.7.3")->rules.buildCeiling == 128);
static_assert(FindGenerator("bedrock")->rules.AttackScale("diamond_sword", 1) == 1);
static_assert(FindGenerator("java")->rules.AttackScale("diamond_sword", 1) < 0.3f);
static_assert(FindGenerator("java")->rules.AttackScale("diamond_sword", 15) == 1);

namespace {
    // One origin populates a two-by-two area. Compare legacy block IDs before subsequent
    // neighbour passes, without metadata or live block updates. The reference harness uses
    // a simple sky visibility test. Flowing spring cases are tracked separately in the docs.
    int32_t PopulationHash(int seed) {
        const beta::BetaTerrain terrain(seed);
        std::array<beta::Blocks, 4> area;
        for (int q = 0; q < 4; ++q) {
            const int x = q % 2, z = q / 2;
            const auto climate = terrain.Weather(x * 16, z * 16);
            terrain.Generate(x, z, climate, area[q]);
            terrain.Surface(x, z, climate, area[q]);
            beta::Carve(seed, x, z, area[q]);
        }
        const auto sample = [&](int x, int y, int z) {
            return area[x / 16 + 2 * (z / 16)][beta::Index(x & 15, y, z & 15)];
        };
        beta::Decorator pass(sample, seed, 0, 0);
        const auto result = pass.Run(terrain.ClimateAtPoint(16, 16).Vegetation(), terrain.TreeNoise(0, 0));
        for (int q = 0; q < 4; ++q)
            for (auto [x, y, z, id] : result[q]) {
                if (id == 104)
                    id = 31;
                else if (id >= 100)
                    id = id % 2 ? 18 : 17;
                area[q][beta::Index(x, y, z)] = id;
            }
        uint32_t hash = 1;
        for (int x = 0; x < 32; ++x)
            for (int z = 0; z < 32; ++z)
                for (int y = 0; y < 128; ++y)
                    hash = hash * 31 + sample(x, y, z);
        return static_cast<int32_t>(hash);
    }

    int32_t ArrayHash(const beta::Blocks& blocks) {
        uint32_t hash = 1;
        for (auto id : blocks)
            hash = hash * 31 + id;
        return static_cast<int32_t>(hash);
    }

    // Arrays.hashCode of the 128-high columns returned by the Beta client, before population.
    struct Fixture {
        int64_t seed;
        int x, z;
        int32_t density, surface, caves;
    };
    constexpr Fixture samples[] = {
        {0, 0, 0, 122911470, -744240856, -744240856},
        {42, -2, 1, 1816347560, -1627451347, 23447050},
        {-17, 25, -8, -738564203, 315782669, 315782669},
        {123456789, 100, 100, -433135946, 2066078771, 525190548},
        {-7158278820LL, -140, 260, 1512952236, 1424898488, -1139960872},
        {-6800364879LL, -133, 247, -604920263, -1901382211, 2008825898},
    };
}

static_assert(FindGenerator("beta-1.7.3")->rules.Healing("minecraft:golden_apple", 4) == 42);
static_assert(FindGenerator("beta-1.7.3")->rules.Healing("cookie", 2) == 1);
static_assert(FindGenerator("java")->rules.Healing("cookie", 2) == 2);

int main() {
    // Isolated ore pass on a solid stone volume, compared with the supplied client.
    beta::Decorator pass([](int, int, int) { return uint8_t(1); }, 342, 0, 0);
    pass.Vein(4, 56, 10, 32, 14);
    const auto changes = pass.Finish();
    std::array<uint8_t, 32 * 32 * 128> volume{};
    for (int q = 0; q < 4; ++q)
        for (auto [x, y, z, block] : changes[q])
            volume[((x + 16 * (q % 2)) * 32 + z + 16 * (q / 2)) * 128 + y] = block;
    uint32_t hash = 1;
    for (auto id : volume)
        hash = hash * 31 + id;
    if (int32_t(hash) != -582186121)
        return 9;

    constexpr std::pair<int, int32_t> population[] = {
        {0, 1095074013}, {2, 1272038270}, {3, 376056364}, {5, -1732262751},
        {6, -1188203526}, {7, -1745482473}, {8, -321979742}, {9, 2081690146},
    };
    for (auto [seed, expected] : population)
        if (PopulationHash(seed) != expected) {
            std::cerr << "Population mismatch for seed " << seed << '\n';
            return 10;
        }
    ServerConfig config;
    for (const auto& profile : kGenerators) {
        config.generator = profile.id;
        config.superflat = false;
        if (config.Flat())
            return 7;
        config.superflat = true;
        if (!config.Flat() || &config.Rules() != &profile.rules ||
            config.FlatBase() != (profile.terrain == TerrainKind::Beta173 ? 0 : -64))
            return 8;
    }
    for (const auto& test : samples) {
        const beta::BetaTerrain terrain(test.seed);
        const auto climate = terrain.Weather(test.x * 16, test.z * 16);
        beta::Blocks blocks;
        terrain.Generate(test.x, test.z, climate, blocks);
        if (ArrayHash(blocks) != test.density)
            return 1;
        terrain.Surface(test.x, test.z, climate, blocks);
        if (ArrayHash(blocks) != test.surface)
            return 2;
        beta::Carve(test.seed, test.x, test.z, blocks);
        if (ArrayHash(blocks) != test.caves)
            return 3;
    }
    const std::array<ChunkPos, 2> batch{{{-1, 0}, {0, 0}}};
    for (int radius : {1, 2}) {
        const DecorationPlan plan(batch, radius);
        if (plan.wanted.size() != (radius == 1 ? 12u : 30u))
            return 4;
        for (size_t i = 0; i < batch.size(); ++i)
            for (int dz = -radius; dz <= radius; ++dz)
                for (int dx = -radius; dx <= radius; ++dx)
                    if (plan.wanted.at(plan.regions[i][DecorationSlot(dx, dz)]) !=
                        ChunkPos{batch[i].x + dx, dz})
                        return 5;
    }
    std::cout << "Generator profiles, chunk neighbourhoods and Beta reference columns passed.\n";
}
