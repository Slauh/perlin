// Systems on their own: a registry, a few components and one turn, without a server.
#include "test_util.hpp"

#include "world/actor/Turn.hpp"
#include "world/actor/combat/Knockback.hpp"
#include "world/actor/component/Components.hpp"
#include "world/actor/mob/MobComponents.hpp"
#include "world/actor/mob/AnimalRules.hpp"
#include "world/actor/mob/MobRegistry.hpp"
#include "world/actor/system/BreedingSystem.hpp"
#include "world/actor/system/EffectSystem.hpp"
#include "world/actor/system/GrowthSystem.hpp"
#include "world/actor/system/MobMotionSystem.hpp"
#include "world/actor/system/SteeringSystem.hpp"

#include <cmath>
#include <cstdio>

using namespace perlin::server;
using namespace perlin::server::actor;

namespace {
    entt::handle make(entt::registry& world, const char* type) {
        const entt::handle mob(world, world.create());
        const auto* known = MobRegistry::Instance().Find(type);
        CHECK(known);
        mob.emplace<ActorId>(kFirstActorId);
        mob.emplace<Definition>(&known->def);
        mob.emplace<Position>();
        mob.emplace<Velocity>();
        describeMob(mob, *known);
        return mob;
    }

    void definitions() {
        entt::registry world;
        const auto creeper = make(world, "minecraft:creeper"), sheep = make(world, "minecraft:sheep"),
                   enderman = make(world, "minecraft:enderman"),
                   dragon = make(world, "minecraft:ender_dragon");
        for (const auto* id :
             {"minecraft:axolotl", "minecraft:iron_golem", "minecraft:snow_golem", "minecraft:zombie_pigman"})
            CHECK(!make(world, id).all_of<Hunts>());
        for (const auto* id : {"minecraft:armadillo", "minecraft:axolotl", "minecraft:bee", "minecraft:camel",
                               "minecraft:fox", "minecraft:hoglin", "minecraft:ocelot", "minecraft:strider"})
            CHECK((make(world, id).all_of<Breeds, Grows>()));
        const auto parrot = make(world, "minecraft:parrot");
        const auto* rules = animalRules(*parrot.get<Definition>().def);
        CHECK(!parrot.all_of<Breeds>());
        CHECK(rules && rules->breed.empty() && rules->tame.size() == 6 && rules->tameChance == .33f);
        for (const auto* id : {"minecraft:wolf", "minecraft:cat"}) {
            const auto pet = make(world, id);
            const auto* petRules = animalRules(*pet.get<Definition>().def);
            CHECK(petRules && petRules->tameHealth == (std::string_view(id) == "minecraft:wolf" ? 40 : 20));
        }
        CHECK((creeper.all_of<Explodes, Hunts, Hostile>()));
        CHECK(!creeper.all_of<Fuse>()); // only while it swells
        CHECK((sheep.all_of<Woolly, Breeds, Grows, Timid>()) && !(sheep.any_of<Hunts, Explodes>()));
        CHECK(enderman.all_of<Hostile>() && !enderman.all_of<Hunts>());
        CHECK(dragon.all_of<Dragon>() && !(dragon.any_of<Pace, Bow>()));
        CHECK((make(world, "minecraft:parched").all_of<Undead, ResistsPoison>()));
        CHECK(!make(world, "minecraft:spider").all_of<Undead>());
        CHECK((parrot.all_of<Flies, Perches>()) && !make(world, "minecraft:bat").all_of<Perches>());
        CHECK(make(world, "minecraft:skeleton").all_of<FleesSun>());
        CHECK(!make(world, "minecraft:zombie").all_of<FleesSun>());
    }

    void turnsOnlyReachMatchingActors() {
        entt::registry world;
        const auto cow = make(world, "minecraft:cow"), bat = make(world, "minecraft:bat");
        const auto falls = turn<fall>(world);
        falls(cow);
        falls(bat);
        CHECK(cow.get<Velocity>().y < 0 && bat.get<Velocity>().y == 0);
        cow.emplace<InWater>();
        const double before = cow.get<Velocity>().y;
        falls(cow);
        CHECK(cow.get<Velocity>().y == before);
    }

    void restingParrotsSink() {
        entt::registry world;
        const auto parrot = make(world, "minecraft:parrot"), bat = make(world, "minecraft:bat");
        const auto sinks = turn<sinkToPerch>(world);
        parrot.emplace<Goal>();
        sinks(parrot);
        CHECK(parrot.get<Velocity>().y == 0);
        parrot.remove<Goal>();
        for (int i = 0; i < 40; ++i) {
            sinks(parrot);
            sinks(bat);
        }
        CHECK(parrot.get<Velocity>().y < -0.05 && parrot.get<Velocity>().y > -0.2);
        CHECK(bat.get<Velocity>().y == 0);
    }

    void pushesFollowTheMob() {
        const auto close = [](double value, double expected) {
            return std::abs(value - expected) < 1e-6;
        };
        entt::registry world;
        const auto golem = make(world, "minecraft:iron_golem"), hoglin = make(world, "minecraft:hoglin");
        CHECK(golem.get<PushResistance>().value == 1.0f && hoglin.get<PushResistance>().value == 0.6f);
        CHECK(!make(world, "minecraft:zombie").all_of<PushResistance>());

        Velocity walked{0.1, 0, 0};
        knockBack(walked, 0, 2, pushOf(0.4), 0);
        CHECK(close(walked.x, 0.05) && close(walked.y, 0.4) && close(walked.z, 0.4));
        knockBack(walked, 0, 2, bedrockExtraPush(true, 0), 0);
        CHECK(close(walked.y, 0.32) && close(walked.z, 0.6));
        Velocity firm{0.1, 0, 0};
        knockBack(firm, 0, 2, pushOf(0.4), 1);
        CHECK(firm.x == 0.1 && firm.y == 0 && firm.z == 0);
    }

    void walkingKeepsAPush() {
        entt::registry world;
        const auto zombie = make(world, "minecraft:zombie");
        zombie.emplace_or_replace<Rotation>();
        zombie.emplace_or_replace<Goal>(Goal{0, 0, 10, 0, 0, 10});
        zombie.get<Pace>().speed = 0.23;
        zombie.emplace<OnGround>();
        zombie.get<Velocity>() = {0, 0.4, -0.4};
        turn<steer>(world)(zombie);
        CHECK(zombie.get<Velocity>().z < -0.3 && zombie.get<Velocity>().y == 0.4);
    }

    void stepsUpRightInFrontOfTheBlock() {
        entt::registry world;
        const auto zombie = make(world, "minecraft:zombie");
        zombie.emplace_or_replace<Rotation>();
        zombie.emplace<OnGround>();
        const auto jumpsTo = [&](double z, double y) {
            zombie.get<Velocity>() = {};
            zombie.emplace_or_replace<Goal>(Goal{0, y, z, 0, y, z});
            turn<steer>(world)(zombie);
            return zombie.get<Velocity>().y > 0;
        };
        CHECK(jumpsTo(0.9, 1));
        CHECK(!jumpsTo(6, 1));
        CHECK(!jumpsTo(0.9, 5));
        CHECK(!jumpsTo(0.9, 0));
    }

    void statesEndWithTheirTime() {
        entt::registry world;
        world.ctx().emplace<Outbox>();
        const auto calf = make(world, "minecraft:cow");
        calf.emplace<Baby>(2);
        const auto grows = turn<growUp>(world);
        grows(calf);
        CHECK(calf.all_of<Baby>());
        calf.emplace<GrowthPaused>();
        grows(calf);
        CHECK(calf.all_of<Baby>());
        calf.remove<GrowthPaused>();
        grows(calf);
        CHECK(!calf.all_of<Baby>() && world.ctx().get<Outbox>().events.size() == 1);

        calf.emplace<InLove>(1);
        calf.emplace<Courting>(kFirstActorId + 1);
        turn<fallOutOfLove>(world)(calf);
        CHECK(!(calf.any_of<InLove, Courting>()));

        const auto dragon = make(world, "minecraft:ender_dragon");
        calf.emplace<Invulnerable>(4);
        dragon.emplace<Invulnerable>(4);
        const auto recovers = turn<recoverFromHurt>(world);
        for (int i = 0; i < 2; ++i) {
            recovers(calf);
            recovers(dragon);
        }
        CHECK(calf.all_of<Invulnerable>() && !dragon.all_of<Invulnerable>());
    }
}

int main() {
    definitions();
    turnsOnlyReachMatchingActors();
    restingParrotsSink();
    pushesFollowTheMob();
    walkingKeepsAPush();
    stepsUpRightInFrontOfTheBlock();
    statesEndWithTheirTime();
    std::printf("actor_systems_test: %d failures\n", g_failed);
    return g_failed ? 1 : 0;
}
