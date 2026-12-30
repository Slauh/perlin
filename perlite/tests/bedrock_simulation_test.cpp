#include "server/level/Daylight.hpp"
#include "server/blocks/FlowDepth.hpp"
#include "server/blocks/ScheduledTicks.hpp"
#include "world/actor/spawn/SpawnDistance.hpp"

#include <cstdlib>

using namespace perlin::server;
namespace distanceRules = perlin::server::actor::spawnDistance;

static_assert(flowDepth::closedFaces(false) == 1);
static_assert(flowDepth::closedFaces(true) == 2);
static_assert(flowDepth::closedFaces(false, 0) == 33);
static_assert(flowDepth::closedFaces(true, 3) == 6);
static_assert(flowDepth::settled(0, 1, 0, 1, true) == 0);
static_assert(flowDepth::settled(0, 1, 0, 1, false) == 8);
static_assert(flowDepth::settled(0, 1, -1, 2, true) == 0);
static_assert(flowDepth::settled(7, 1, -1, 0, true) == -1);
static_assert(flowDepth::settled(6, 2, -1, 0, false) == -1);
static_assert(flowDepth::horizontal(12, 2) == 1);
static_assert(flowDepth::slopeStart(6) == 3);
static_assert(flowDepth::slopeStart(8) == 1);
static_assert(!distanceRules::allowed(23 * 23, 4));
static_assert(distanceRules::allowed(44 * 44, 4));
static_assert(!distanceRules::allowed(45 * 45, 4));
static_assert(distanceRules::allowed(128 * 128, 8));

int main() {
    const auto noon = Daylight::at(6000, false, false, false);
    const auto midnight = Daylight::at(18000, false, false, false);
    if (noon.power(15, false) != 15 || noon.power(15, true) != 0 ||
        midnight.power(15, false) != 0 || midnight.power(15, true) != 11)
        return 5;
    for (int t = 0; t < 24000; ++t) {
        const auto clear = Daylight::at(t, true, false, false);
        const auto rain = Daylight::at(t, true, true, false);
        const auto storm = Daylight::at(t, true, true, true);
        if (clear.darkening > rain.darkening || rain.darkening > storm.darkening ||
            storm.darkening > 11 || clear.darkening < 0 ||
            clear.radians != Daylight::at(t + 1, false, false, false).radians)
            return 6;
        for (int sky = 0; sky <= 15; ++sky) {
            if (clear.power(sky, false) > sky || clear.power(sky, true) > 15 ||
                rain.power(sky, false) > clear.power(sky, false) ||
                storm.power(sky, true) < rain.power(sky, true))
                return 7;
        }
    }
    for (int d = 0; d < 16; ++d)
        if (flowDepth::settled(99, 1, d, 0, false) != 8 + d % 8)
            return EXIT_FAILURE;
    int idle = 0, calls = 0;
    const auto roll = [&](int n) { ++calls; return n == 800; };
    for (int i = 0; i < 599; ++i)
        if (distanceRules::despawn(40 * 40, 4, idle, roll) || calls)
            return EXIT_FAILURE;
    if (!distanceRules::despawn(40 * 40, 4, idle, roll) || calls != 1)
        return EXIT_FAILURE;
    if (distanceRules::despawn(32 * 32, 4, idle, roll) || idle != 0)
        return EXIT_FAILURE;
    if (!distanceRules::despawn(45 * 45, 4, idle, roll) || calls != 1)
        return EXIT_FAILURE;
    ScheduledTicks ticks;
    const BlockPos p{0, 1, 2, 3};
    ticks.Add(BlockTick::Flow, p, 120);
    ticks.Add(BlockTick::Flow, p, 30);
    if (!ticks.Take(BlockTick::Flow, 119).empty() || ticks.Take(BlockTick::Flow, 120).size() != 1)
        return EXIT_FAILURE;
}
