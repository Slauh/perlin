#include "world/level/block/RodBounds.hpp"
#include "world/level/block/Blocks.hpp"
#include "world/level/block/PlacementState.hpp"
#include <cstdio>
using namespace perlin;

int main() {
    auto& registry = BlockRegistry::Instance();
    const auto rod = registry.Intern("minecraft:end_rod", {{"facing_direction", 0}});
    const auto lightning = registry.Intern("minecraft:lightning_rod", {{"facing_direction", 0}});
    const auto log = registry.Intern("minecraft:oak_log", {{"pillar_axis", std::string("y")}});
    const auto dispenser = registry.Intern("minecraft:dispenser", {{"facing_direction", 0}});
    constexpr const char* sides[] = {"top", "top", "south", "north", "east", "west"};
    const auto dir = [&](uint16_t id) { return registry.StateInt(id, "facing_direction", -1); };
    for (int face = 0; face < 6; ++face) {
        const PlacementAim aim{.face = face};
        const auto first = OrientedState(registry, rod, aim);
        const auto second = OrientedState(registry, rod, {.face = face, .support = first});
        const auto third = OrientedState(registry, rod, {.face = face, .support = second});
        if (dir(first) != (face < 2 ? face : face ^ 1) || dir(second) != (dir(first) ^ 1) ||
            first != third || dir(OrientedState(registry, lightning, aim)) != face)
            return 1;
        const auto bounds = EndRodBounds(dir(first));
        if (bounds != EndRodBounds(dir(second)) || bounds[face < 2 ? 4 : face < 4 ? 5 : 3] != 1)
            return 5;
        const auto axis = registry.StateString(OrientedState(registry, log, aim), "pillar_axis", "");
        if (axis != (face < 2 ? "y" : face < 4 ? "z" : "x"))
            return 2;
        if (!face)
            continue;
        for (const char* name : {"torch", "soul_torch", "copper_torch", "redstone_torch"}) {
            const auto torch = registry.Intern(std::string("minecraft:") + name,
                                               {{"torch_facing_direction", std::string("unknown")}});
            if (registry.StateString(OrientedState(registry, torch, aim), "torch_facing_direction", "") != sides[face])
                return 3;
        }
    }
    if (dir(OrientedState(registry, dispenser, {.feet = {0, 1, 0}})) != 1 ||
        dir(OrientedState(registry, dispenser, {.feet = {0, -2, 0}})) != 0)
        return 4;
    std::puts("Rod chains, lightning rods, log axes, torches and dispenser elevation passed");
}
