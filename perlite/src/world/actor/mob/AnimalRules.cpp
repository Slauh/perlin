#include "world/actor/mob/AnimalRules.hpp"

#include "world/actor/component/Breeds.hpp"
#include "world/actor/mob/MobDef.hpp"
#include "world/actor/mob/VanillaEntities.hpp"

#include <string>
#include <string_view>
#include <unordered_map>

namespace perlin::server::actor {
    namespace {
        std::unordered_map<std::string, VanillaAnimal> builtInRules() {
            std::unordered_map<std::string, VanillaAnimal> out;
            auto add = [&](std::string n, std::initializer_list<const char*> items) {
                auto& a = out["minecraft:" + n];
                a.growTicks = 24000;
                a.goldenDandelion = true;
                for (auto* i : items) {
                    a.breed.push_back(std::string("minecraft:") + i);
                    a.feed.push_back({a.breed.back(), .1f});
                }
                return &a;
            };
            for (auto* n : {"cow", "sheep", "mooshroom", "goat"})
                add(n, {"wheat"});
            add("pig", {"carrot", "beetroot", "potato"});
            add("chicken", {"wheat_seeds", "beetroot_seeds", "melon_seeds", "pumpkin_seeds", "pitcher_pod",
                            "torchflower_seeds"});
            add("rabbit", {"golden_carrot", "carrot", "dandelion"});
            add("armadillo", {"spider_eye"});
            add("axolotl", {"tropical_fish_bucket"});
            add("bee", {"poppy", "blue_orchid", "allium", "azure_bluet", "red_tulip", "orange_tulip", "white_tulip", "pink_tulip", "oxeye_daisy", "cornflower", "lily_of_the_valley", "dandelion", "wither_rose", "sunflower", "lilac", "rose_bush", "peony", "flowering_azalea", "azalea_leaves_flowered", "mangrove_propagule", "pitcher_plant", "torchflower", "cherry_leaves", "pink_petals", "wildflowers", "cactus_flower", "chorus_flower", "spore_blossom"});
            add("camel", {"cactus"});
            add("fox", {"sweet_berries", "glow_berries"});
            add("hoglin", {"crimson_fungus"});
            add("ocelot", {"cod", "salmon"});
            add("strider", {"warped_fungus"});
            auto* wolf =
                add("wolf", {"chicken", "cooked_chicken", "beef", "cooked_beef", "mutton", "cooked_mutton",
                             "porkchop", "cooked_porkchop", "rabbit", "cooked_rabbit", "rotten_flesh"});
            wolf->tame = {"minecraft:bone"};
            wolf->tameChance = .33f;
            wolf->tameHealth = 40;
            wolf->requireTame = true;
            wolf->requireFullHealth = true;
            for (auto [n, h] : std::initializer_list<std::pair<const char*, float>>{{"chicken", 4},
                                                                                    {"cooked_chicken", 12},
                                                                                    {"beef", 6},
                                                                                    {"cooked_beef", 16},
                                                                                    {"mutton", 4},
                                                                                    {"cooked_mutton", 12},
                                                                                    {"porkchop", 6},
                                                                                    {"cooked_porkchop", 16},
                                                                                    {"rabbit", 6},
                                                                                    {"cooked_rabbit", 10},
                                                                                    {"rotten_flesh", 4},
                                                                                    {"cod", 4},
                                                                                    {"salmon", 4},
                                                                                    {"cooked_cod", 10},
                                                                                    {"cooked_salmon", 12}})
                wolf->heal.push_back({std::string("minecraft:") + n, h});
            auto* cat = add("cat", {"cod", "salmon"});
            cat->tame = cat->breed;
            cat->tameChance = .33f;
            cat->tameHealth = 20;
            cat->requireTame = true;
            cat->requireFullHealth = true;
            cat->allowSitting = true;
            cat->heal = {{"minecraft:cod", 2}, {"minecraft:salmon", 2}};
            auto& parrot = out["minecraft:parrot"];
            parrot.tame = {"minecraft:wheat_seeds", "minecraft:pumpkin_seeds", "minecraft:melon_seeds",
                           "minecraft:beetroot_seeds", "minecraft:pitcher_pod", "minecraft:torchflower_seeds"};
            parrot.tameChance = .33f;
            return out;
        }
    }

    const VanillaAnimal* animalRules(const MobDef& def) {
        const bool parrot = std::string_view(def.baseId ? def.baseId : def.id) == "minecraft:parrot";
        if (!(def.flags & mobflag::Breeds) && !parrot) {
            return nullptr;
        }
        if (const auto* vanilla = VanillaEntities::Instance().Get(def.id);
            vanilla && ((vanilla->animal.growTicks > 0 && !vanilla->animal.breed.empty()) ||
                        (parrot && !vanilla->animal.tame.empty()))) {
            return &vanilla->animal;
        }
        static const auto rules = builtInRules();
        const auto it = rules.find(def.baseId ? def.baseId : def.id);
        return it == rules.end() ? nullptr : &it->second;
    }
}
