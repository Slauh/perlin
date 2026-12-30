#include "world/level/levelgen/nether/Basalt.hpp"
#include "test_util.hpp"
#include "world/actor/component/Bow.hpp"
#include "world/level/levelgen/feature/SurfaceShapes.hpp"
#include "server/blocks/CircuitDelay.hpp"

using namespace perlin::server;
using namespace perlin::server::bedrock;

namespace {
    struct Cavern {
        struct {
            int basalt = 1, blackstone = 2, lava = 3, magma = 4, soulSoil = 5, soulSand = 6, netherrack = 7,
                bedrock = 8;
        } blocks;
        int cells[25][25][128]{};
        int Get(int x, int y, int z) const {
            if (std::abs(x) > 12 || std::abs(z) > 12 || y < 1 || y > 126)
                return blocks.bedrock;
            return cells[x + 12][z + 12][y];
        }
        bool Air(int x, int y, int z) const {
            return !Get(x, y, z);
        }
        bool Solid(int x, int y, int z) const {
            return !Air(x, y, z) && Get(x, y, z) != blocks.lava;
        }
        void Set(int x, int y, int z, int id) {
            CHECK(std::abs(x) <= 12 && std::abs(z) <= 12 && y >= 1 && y <= 126);
            cells[x + 12][z + 12][y] = id;
        }
    };

    void TestBasalt() {
        Cavern cave;
        MersenneTwister random(47);
        for (int x = -12; x <= 12; ++x)
            for (int z = -12; z <= 12; ++z) {
                cave.Set(x, 30, z, cave.blocks.blackstone);
                cave.Set(x, 70, z, cave.blocks.soulSoil);
            }
        nether::HangingPillar(cave, 0, 68, 0, random);
        CHECK(cave.Air(0, 68, 0));
        nether::HangingPillar(cave, 0, 69, 0, random);
        for (int y = 31; y < 70; ++y)
            CHECK(cave.Get(0, y, 0) == cave.blocks.basalt);
        CHECK(cave.Get(0, 70, 0) == cave.blocks.soulSoil);
        for (int i = 0; i < 12; ++i)
            nether::BasaltColumns(cave, 7, 42, 0, random);
        bool found = false;
        for (int x = 4; x <= 12; ++x)
            for (int z = -10; z <= 10; ++z)
                found |= cave.Get(x, 31, z) == cave.blocks.basalt;
        CHECK(found);
        Cavern delta;
        MersenneTwister rimless(4);
        for (int x = -10; x <= 10; ++x)
            for (int z = -10; z <= 10; ++z) {
                delta.Set(x, 49, z, delta.blocks.netherrack);
                delta.Set(x, 50, z, delta.blocks.netherrack);
            }
        delta.Set(0, 50, 0, 0);
        nether::LavaDelta(delta, 0, 55, 0, rimless);
        CHECK(delta.Get(0, 50, 0) == delta.blocks.lava);
        CHECK(delta.Air(0, 51, 0));
    }
}

int main() {
    TestBasalt();
    VanillaRangedAttack attack{16, 20, 40};
    attack.sightTicks = 1;
    attack.shots = 2;
    attack.burstTicks = 3;
    actor::Bow bow{};
    bow.Observe(1, 1, true);
    CHECK(bow.Hold(attack, 8, 16));
    CHECK(!bow.Fire(attack, 8, 16, true));
    CHECK(bow.cooldown == 30);
    for (int i = 0; i < 30; ++i)
        CHECK(!bow.Fire(attack, 8, 16, true));
    CHECK(!bow.Fire(attack, 8, 16, false));
    CHECK(!bow.Fire(attack, 17, 16, true));
    CHECK(bow.Fire(attack, 8, 16, true));
    CHECK(!bow.Fire(attack, 8, 16, true));
    CHECK(!bow.Fire(attack, 8, 16, true));
    CHECK(bow.Fire(attack, 8, 16, true));
    CHECK(bow.cooldown == 30 && bow.remaining == 0);
    bow.Observe(1, 2, false);
    CHECK(!bow.Hold(attack, 8, 16));
    attack.minimum = 4;
    attack.follow = true;
    bow.Observe(2, 3, true);
    CHECK(!bow.Hold(attack, 8, 16));
    CHECK(bow.Hold(attack, 4.5, 16));
    for (int delay = 1; delay <= 4; ++delay) {
        RepeaterLine line(false);
        for (int tick = 1; tick < delay; ++tick)
            CHECK(!line.Advance(true, delay));
        CHECK(line.Advance(true, delay));
    }
    for (bool on : {false, true}) {
        RepeaterLine line(on);
        CHECK(line.Advance(!on, 4) == on);
        CHECK(line.Advance(!on, 4) == on);
        line.Lock();
        for (int i = 0; i < 6; ++i)
            CHECK(line.Advance(on, 4) == on);
        CHECK(line.Settled(on));
    }
    int tall = 0;
    for (uint32_t seed = 0; seed < 4096; ++seed) {
        MersenneTwister ice(seed), rock(seed), expected(seed);
        int top = 0, count = 0;
        BuildIceSpike(ice, 64, 63, [&](int x, int y, int z, bool root) {
            CHECK(std::abs(x) <= 3 && std::abs(z) <= 3);
            CHECK(!root || y > 50);
            if (!x && !z)
                top = std::max(top, y);
            return y >= 63;
        });
        CHECK(top >= 70 && top <= 115);
        tall += top >= 80;
        BuildForestRock(rock, [&](int x, int y, int z) {
            CHECK(x >= -3 && x <= 1 && y >= -3 && y <= 1 && z >= -3 && z <= 1);
            ++count;
        });
        CHECK(count >= 3 && count <= 57);
        expected.Skip(18);
        CHECK(rock.NextU32() == expected.NextU32());
    }
    CHECK(tall > 0);
    std::printf("4096 seeds, %d tall spikes, %d failures\n", tall, g_failed);
    return g_failed ? 1 : 0;
}
