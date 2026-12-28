#include "world/level/GeneratorProfile.hpp"
#include "world/level/levelgen/DecorationPlan.hpp"
#include "world/level/levelgen/beta/BetaTerrain.hpp"
#include "world/level/levelgen/beta/BetaRegion.hpp"
#include <iostream>
#include "server/Config.hpp"

using namespace perlin;
using namespace perlin::server;
using namespace perlin::worldgen;

static_assert(!FindGenerator("beta-1.7.3")->rules.endDimension);
static_assert(FindGenerator("java")->rules.endDimension && FindGenerator("bedrock")->rules.endDimension);
static_assert(BetaHealing("custom:apple", 7) == 7);
static_assert(BetaHealing("minecraft:cooked_cod", 0) == 5);
static_assert(JavaAttackSpeed("iron_pickaxe") == 1.2f);
static_assert(kGenerators.size() == 3);
static_assert(FindGenerator("flat") == FindGenerator("bedrock"));
static_assert(FindGenerator("unknown") == nullptr);
static_assert(FindGenerator("vanilla") == FindGenerator("bedrock"));
static_assert(!FindGenerator("beta-1.7.3")->rules.hunger);
static_assert(!FindGenerator("beta-1.7.3")->rules.sprint);
static_assert(!FindGenerator("beta-1.7.3")->rules.modernPostures);
static_assert(FindGenerator("bedrock")->rules.modernPostures);
static_assert(FindGenerator("java")->rules.modernPostures);
static_assert(FindGenerator("beta-1.7.3")->rules.buildCeiling == 128);
static_assert(FindGenerator("bedrock")->rules.AttackScale("diamond_sword", 1) == 1);
static_assert(FindGenerator("java")->rules.AttackScale("diamond_sword", 1) < 0.3f);
static_assert(FindGenerator("java")->rules.AttackScale("diamond_sword", 15) == 1);

namespace {
    // One origin populates a two-by-two area. Compare legacy block IDs before subsequent
    // neighbour passes, without metadata or live block updates. The reference harness uses
    // vertical sky light with one level lost per leaf. Seeds 1 and 4 cover cactus draws and immediate water flow.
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
        const auto result =
            pass.Run(terrain.ClimateAtPoint(16, 16).Vegetation(), terrain.TreeNoise(0, 0), false);
        for (int q = 0; q < 4; ++q)
            for (auto [x, y, z, id, depth] : result[q]) {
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
    // Java Arrays.hashCode from the Beta client after carving, x then z.
    constexpr std::array<int32_t, 100> raw42{
        27430403,    203303586,   842823133,   1158006674,  -1677141713, 619980181,   -2051874151,
        2009840265,  830136485,   -1715717445, 139191791,   778774402,   520814832,   1051960061,
        -437816656,  -1684950816, 1173303103,  1135432810,  -468010204,  -1083404179, 1989852550,
        313012896,   -1101363857, 1129389005,  4821453,     -2114687201, -425687499,  1632600845,
        -801632909,  -1518310963, 1322804825,  -68623620,   262436537,   -1992013519, -1884570583,
        1502364721,  23447050,    993808013,   480263104,   1584702026,  -1111224929, 1103605933,
        -2129471563, -2038177062, 1901840847,  410629677,   403202453,   -1914663025, 1124085901,
        1380727893,  890646012,   1036586710,  1257812872,  190582894,   -1203317128, -1920799877,
        1224772720,  -1799799136, 934602593,   -869780512,  1532883971,  -824019559,  919903836,
        848111835,   546215738,   -42644607,   -1036405026, -1614311205, 2063765932,  -1279229454,
        1599090640,  551560085,   785740252,   -165628744,  421478049,   -577598125,  -446340282,
        404504575,   282299374,   -548869717,  1848323628,  -335054511,  1034142108,  1044162886,
        -635860852,  216970316,   182365573,   -29538455,   942398078,   -848305044,  557535068,
        -1589113716, 1198783799,  -2109410691, 1184836617,  544165735,   1359084532,  -2048578237,
        -1138384850, -5878675,
    };
    beta::BetaRegion region(42);
    for (int x = -5; x < 5; ++x)
        for (int z = -5; z < 5; ++z)
            if (ArrayHash(region.Base(x, z)->blocks) != raw42[(x + 5) * 10 + z + 5]) {
                std::cerr << "Seed 42 terrain mismatch at " << x << ", " << z << '\n';
                return 12;
            }
    // Isolated ore pass on a solid stone volume, compared with the supplied client.
    beta::Decorator pass(
        [](int, int, int) {
            return uint8_t(1);
        },
        342, 0, 0);
    pass.Vein(4, 56, 10, 32, 14);
    const auto changes = pass.Finish();
    std::array<uint8_t, 32 * 32 * 128> volume{};
    for (int q = 0; q < 4; ++q)
        for (auto [x, y, z, block, depth] : changes[q])
            volume[((x + 16 * (q % 2)) * 32 + z + 16 * (q / 2)) * 128 + y] = block;
    uint32_t hash = 1;
    for (auto id : volume)
        hash = hash * 31 + id;
    if (int32_t(hash) != -582186121)
        return 9;

    constexpr std::pair<int, int32_t> population[] = {
        {0, 1095074013},  {1, 1504065292}, {2, 1272038270},  {3, 376056364}, {4, 1547847928},
        {5, -1732262751}, {6, -138685317}, {7, -1745482473}, {8, -60126365}, {9, 2081690146},
    };
    for (auto [seed, expected] : population)
        if (PopulationHash(seed) != expected) {
            std::cerr << "Population mismatch for seed " << seed << '\n';
            return 10;
        }
    static_assert(!FindGenerator("beta-1.7.3")->rules.CanBuild(-1));
    static_assert(FindGenerator("beta-1.7.3")->rules.CanBuild(127));
    static_assert(!FindGenerator("beta-1.7.3")->rules.CanBuild(128));
    std::array<uint8_t, 128> stack{7, 9, 0, 13, 12, 0, 1, 12};
    beta::SettleColumn(
        [&](int y) {
            return stack[y];
        },
        [&](int y, int id) {
            stack[y] = id;
        });
    if (stack != std::array<uint8_t, 128>{7, 13, 12, 0, 0, 0, 1, 12})
        return 12;
    // Reference hash includes overwritten slots and every empty roll.
    beta::Random loot(42);
    uint32_t lootHash = 1;
    for (int n = 0; n < 1024; ++n)
        for (const auto& item : beta::DungeonChest(loot))
            lootHash = lootHash * 31 + item.id * 16 + item.count;
    if (lootHash != 599202836 || loot.NextInt() != 1805779393)
        return 11;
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
