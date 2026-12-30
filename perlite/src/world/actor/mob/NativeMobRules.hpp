#pragma once
#include "world/actor/mob/VanillaEntities.hpp"
#include "world/actor/mob/MobProfiles.hpp"
#include <string_view>

namespace perlin::server {
    inline std::unordered_map<std::string, VanillaEntity> NativeMobRules() {
        std::unordered_map<std::string, VanillaEntity> out;
        auto add = [&](std::string_view name) -> VanillaEntity& {
            std::string id = "minecraft:" + std::string(name);
            auto& v = out[id];
            v.identifier = id;
            return v;
        };
        for (const auto& row : kMobProfiles) {
            auto& mob = add(row.name);
            mob.width = row.width;
            mob.height = row.height;
            mob.scale = row.scale;
            mob.health = row.health;
            mob.damage = row.damage;
            mob.speed = row.speed;
            mob.babyScale = row.babyScale;
            mob.babyWidth = row.babyWidth;
            mob.babyHeight = row.babyHeight;
            mob.brain = row.brain;
        }
        for (const char* name :
             {"cow", "sheep", "pig", "chicken", "mooshroom", "goat", "rabbit", "wolf", "cat", "horse",
              "donkey", "mule", "fox", "llama", "polar_bear", "ocelot", "armadillo", "frog",
              "axolotl", "bee", "camel", "hoglin", "strider"}) {
            auto& v = add(name);
            v.animal.growTicks = 24000;
            v.animal.goldenDandelion = true;
            if (v.babyScale <= 0)
                v.babyScale = .5f;
        }
        auto& rabbit = add("rabbit");
        rabbit.variants = {0, 1, 2, 3, 4, 5};
        add("horse").variants = {0, 1, 2, 3, 4, 5, 6};
        add("llama").variants = {0, 1, 2, 3};
        add("parrot").variants = {0, 1, 2, 3, 4};
        add("cat").variants = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
        auto& slime = add("slime");
        slime.sizes = {{1, .52f, .52f, 1, 0}, {2, 1.04f, 1.04f, 4, 2}, {4, 2.08f, 2.08f, 16, 4}};
        auto& magma = add("magma_cube");
        magma.sizes = {{1, .52f, .52f, 1, 3}, {2, 1.04f, 1.04f, 4, 4}, {4, 2.08f, 2.08f, 16, 6}};
        return out;
    }
}
