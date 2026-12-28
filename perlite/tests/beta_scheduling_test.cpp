#include "server/blocks/ScheduledTicks.hpp"
#include <cassert>
using namespace perlin::server;
int main() {
    ScheduledTicks queue;
    constexpr BlockPos a{0, 0, 63, 0}, b{0, 1, 63, 0}, c{0, 2, 63, 0};
    constexpr auto flow = BlockTick::Flow;
    queue.Add(flow, a, 30);
    queue.Add(flow, b, 5);
    queue.Add(flow, c, 5);
    queue.Add(flow, b, 6);
    assert(queue.Take(flow, 4).empty());
    assert(queue.Take(flow, 30, 0).empty());
    assert(queue.Take(flow, 30, 1) == std::vector{b});
    assert((queue.Take(flow, 30) == std::vector{c, a}));
    queue.Add(flow, b, 35);
    assert(queue.Take(flow, 35) == std::vector{b});
    queue.Add(BlockTick::Fall, a, 40);
    queue.Add(BlockTick::Fall, a, 40);
    assert((queue.Take(BlockTick::Fall, 40) == std::vector{a, a}));
}
