// Compare ordered decoration, before falling blocks and scheduled fluid ticks.
// An optional argument supplies the reference stream for a bytewise comparison.
#include "world/level/levelgen/beta/BetaRegion.hpp"
#include <fstream>
#include <iostream>
#include <vector>
#include <string>

using namespace perlin::server;

namespace {
    // Java Arrays.hashCode of each column in the client harness, x then z.
    constexpr std::array<uint32_t, 100> expected{
        4115745034u, 530493751u, 2201360361u, 2292689095u, 1864594290u, 172226478u,
        656763273u, 4090322135u, 2944033736u, 362672031u, 2530577419u, 452209025u,
        2214166009u, 4007953505u, 65266336u, 3745647790u, 432557031u, 2453558542u,
        2585167577u, 2855174485u, 2081585065u, 2032015755u, 3415917946u, 4230174113u,
        3772280239u, 1402179015u, 3460249510u, 1639832099u, 975746611u, 1084115057u,
        758063869u, 3002527739u, 2548951380u, 1326037970u, 3833582742u, 1335939592u,
        3543929501u, 3106359725u, 1000159119u, 862978308u, 854615622u, 3801853444u,
        2641711190u, 3763305121u, 35283553u, 2294204786u, 603025229u, 3243357144u,
        4236676134u, 183759212u, 1187703508u, 3912451895u, 403666005u, 3952637184u,
        2260731196u, 1661555248u, 1441173021u, 3585440100u, 2510616742u, 3916633061u,
        851845328u, 270932580u, 2069672408u, 3816708420u, 3806945214u, 1816153874u,
        1937694379u, 2015693894u, 1249038398u, 1052054226u, 2514356994u, 2964949080u,
        2087948038u, 1800106397u, 1250796479u, 2363388524u, 3323068052u, 1877819519u,
        1392079443u, 1730795288u, 3764768648u, 3676288967u, 1746145532u, 2384120997u,
        2383159943u, 2949803613u, 2835189487u, 2106287636u, 363014157u, 269161055u,
        1451254140u, 295822615u, 4214142320u, 3601823703u, 726077796u, 1358227491u,
        3173488998u, 1387810610u, 1152807737u, 2298231826u,
    };

    uint8_t LegacyId(uint8_t id) {
        if (id < 100)
            return id;
        return id == 104 ? 31 : id % 2 ? 18 : 17;
    }
}

int main(int argc, char** argv) {
    if (argc > 3)
        return 2;
    std::ifstream reference;
    if (argc >= 2)
        reference.open(argv[1], std::ios::binary);
    const int64_t seed = argc == 3 ? std::stoll(argv[2]) : 42;
    beta::BetaRegion region(seed);
    const auto& terrain = region.Terrain();
    beta::Random rng(seed);
    const auto saltX = rng.NextLong() / 2 * 2 + 1;
    const auto saltZ = rng.NextLong() / 2 * 2 + 1;
    std::vector<beta::Blocks> area(18 * 18);
    const auto column = [&](int x, int z) -> beta::Blocks& {
        return area.at((x + 9) * 18 + z + 9);
    };
    for (int x = -9; x <= 8; ++x)
        for (int z = -9; z <= 8; ++z)
            column(x, z) = region.Base(x, z)->blocks;
    for (int x = -9; x <= 7; ++x)
        for (int z = -9; z <= 7; ++z) {
            const auto sample = [&](int u, int h, int v) {
                return column(x + u / 16, z + v / 16)[beta::Index(u & 15, h, v & 15)];
            };
            const auto mixed = bedrock::WrapAdd(bedrock::WrapMul(x, saltX), bedrock::WrapMul(z, saltZ));
            beta::Decorator pass(sample, seed ^ mixed, x * 16, z * 16);
            const auto biome = terrain.ClimateAtPoint(x * 16 + 16, z * 16 + 16).Vegetation();
            const auto delta = pass.Run(biome, terrain.TreeNoise(x * 16, z * 16), false, &terrain);
            for (int q = 0; q < 4; ++q)
                for (const auto& c : delta[q])
                    column(x + q % 2, z + q / 2)[beta::Index(c.x, c.y, c.z)] = c.block;
        }
    int exact = 0;
    for (int x = -5; x < 5; ++x)
        for (int z = -5; z < 5; ++z) {
            auto& blocks = column(x, z);
            uint32_t hash = 1;
            for (auto& id : blocks) {
                id = LegacyId(id);
                hash = hash * 31 + id;
            }
            if (argc >= 2) {
                beta::Blocks original;
                if (!reference.read(reinterpret_cast<char*>(original.data()), original.size()))
                    return 2;
                if (blocks != original) {
                    const auto first = std::mismatch(blocks.begin(), blocks.end(), original.begin());
                    const auto index = first.first - blocks.begin();
                    std::cerr << "First mismatch at " << x * 16 + index / 2048 << ", "
                              << index % 128 << ", " << z * 16 + index / 128 % 16 << " got "
                              << int(*first.first) << " expected " << int(*first.second) << '\n';
                    continue;
                }
            }
            exact += seed != 42 || hash == expected[(x + 5) * 10 + z + 5];
        }
    if (argc == 2 && reference.peek() != std::char_traits<char>::eof())
        return 2;
    std::cout << "Ordered decoration " << exact << "/100 matching columns\n";
    return exact == 100 ? 0 : 1;
}
