#include "world/actor/mob/NativeMobRules.hpp"
#include <cmath>
#include "world/actor/ai/BehaviorTuning.hpp"
#include "world/actor/mob/VanillaEntities.hpp"
#include <iostream>
int main(int argc, char** argv) {
    using namespace perlin::server;
    const auto& cow = actor::TuningFor("minecraft:cow");
    const auto& creeperLook = actor::TuningFor("minecraft:creeper");
    if (cow.lookRange != 6 || cow.floatChance != 0.8f || cow.panicSpeed != 1.25f ||
        creeperLook.minLookTicks != 20 || creeperLook.maxLookTicks != 40 ||
        actor::TuningFor("minecraft:zombie").floatChance != 0.0f)
        return 5;
    VanillaEntity e;
    if (!VanillaEntities::ParseEntity(
            R"({"minecraft:entity":{"description":{"identifier":"test:mob"},"components":{"minecraft:behavior.nearest_attackable_target":{"must_see":true,"must_see_forget_duration":17,"entity_types":[{"filters":{"any_of":[{"test":"is_family","subject":"other","value":"player"},{"test":"is_family","subject":"other","value":"villager"}]},"max_dist":35}]},"minecraft:behavior.ranged_attack":{"attack_range":{"min":4,"max":15},"burst_shots":3,"burst_interval":0.19,"target_in_sight_time":0.5,"in_range_movement_mode":"follow_target","attack_interval":{"min":2,"max":3}},"minecraft:behavior.random_stroll":{"speed_multiplier":0.8,"interval":100}}}})",
            e))
        return 1;
    if (e.brain.playerRange != 35 || e.brain.forgetTicks != 340 || !e.brain.mustSee ||
        e.brain.ranged.radius != 15 || e.brain.ranged.minTicks != 40 || e.brain.ranged.maxTicks != 60 ||
        e.brain.ranged.minimum != 4 || e.brain.ranged.shots != 3 || e.brain.ranged.burstTicks != 3 ||
        e.brain.ranged.sightTicks != 10 || !e.brain.ranged.follow || e.brain.strollInterval != 100)
        return 2;
    if (argc == 2) {
        auto& v = VanillaEntities::Instance();
        auto n = v.Load(argv[1]);
        for (const auto& [id, mob] : NativeMobRules()) {
            const auto* def = v.Get(id);
            if (!def || std::abs(mob.width - def->width) > 1e-5 ||
                std::abs(mob.height - def->height) > 1e-5 || std::abs(mob.speed - def->speed) > 1e-5 ||
                mob.health != def->health || mob.damage != def->damage ||
                mob.brain.ranged.minTicks != def->brain.ranged.minTicks ||
                mob.brain.ranged.maxTicks != def->brain.ranged.maxTicks ||
                mob.brain.playerRange != def->brain.playerRange) {
                std::cerr << "Profile mismatch for " << id << '\n';
                return 6;
            }
        }
        const auto* creeper = v.Get("minecraft:creeper");
        if (!creeper || creeper->brain.swellStart != 2.5f || creeper->brain.swellStop != 6 ||
            creeper->brain.fuseTicks != 30 || creeper->brain.meleeReach != 0 ||
            creeper->brain.meleeSpeed != 1.25f)
            return 4;
        const auto* zombie = v.Get("minecraft:zombie");
        const auto* skeleton = v.Get("minecraft:skeleton");
        const auto* bogged = v.Get("minecraft:bogged");
        if (!zombie || !skeleton || !bogged || zombie->brain.playerRange != 35 ||
            zombie->brain.forgetTicks != 340 || skeleton->brain.ranged.minTicks != 60 ||
            skeleton->brain.hardRanged.minTicks != 40 || bogged->brain.ranged.minTicks != 70 ||
            bogged->brain.hardRanged.minTicks != 50)
            return 3;
        std::cout
            << n
            << " entity documents; zombie 35 blocks/340 ticks, skeleton normal/hard 60/40 ticks, bogged 70/50 ticks\n";
    }
    std::cout << "Mob brain parameter tests passed\n";
}
