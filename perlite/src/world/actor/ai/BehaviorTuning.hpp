#pragma once
#include <algorithm>
#include <string_view>
namespace perlin::server::actor {
    struct BehaviorTuning {
        std::string_view id;
        int lookRange, lookChancePerTenThousand, minLookTicks, maxLookTicks;
        bool randomLook;
        float panicSpeed, floatChance;
    };

    inline const BehaviorTuning& TuningFor(std::string_view id) {
        static constexpr BehaviorTuning entries[] = {
            {"minecraft:allay", 6, 200, 40, 80, true, 2.0f, 0.8f},
            {"minecraft:armadillo", 8, 0, 40, 80, false, 2.0f, 0.8f},
            {"minecraft:axolotl", 6, 200, 40, 80, false, 1.6f, 0.0f},
            {"minecraft:bat", 8, 0, 40, 80, false, 1.6f, 0.8f},
            {"minecraft:bee", 8, 0, 40, 80, false, 1.6f, 0.8f},
            {"minecraft:blaze", 8, 0, 40, 80, true, 1.6f, 0.8f},
            {"minecraft:bogged", 8, 200, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:breeze", 16, 200, 20, 40, true, 1.6f, 0.8f},
            {"minecraft:camel", 6, 200, 40, 80, true, 4.0f, 1.0f},
            {"minecraft:camel_husk", 6, 200, 40, 80, true, 1.6f, 1.0f},
            {"minecraft:cat", 8, 200, 40, 80, false, 1.25f, 0.8f},
            {"minecraft:cave_spider", 6, 200, 40, 80, true, 1.6f, 0.8f},
            {"minecraft:chicken", 6, 200, 40, 80, true, 1.5f, 0.8f},
            {"minecraft:copper_golem", 6, 200, 20, 40, true, 1.5f, 0.0f},
            {"minecraft:cow", 6, 200, 40, 80, true, 1.25f, 0.8f},
            {"minecraft:creeper", 8, 200, 20, 40, true, 1.6f, 0.8f},
            {"minecraft:dolphin", 8, 0, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:donkey", 6, 200, 40, 80, true, 1.2f, 0.0f},
            {"minecraft:drowned", 6, 200, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:elder_guardian", 12, 100, 20, 40, true, 1.6f, 0.0f},
            {"minecraft:enderman", 8, 10000, 40, 80, true, 1.6f, 0.8f},
            {"minecraft:endermite", 8, 0, 40, 80, false, 1.6f, 0.8f},
            {"minecraft:evocation_illager", 3, 10000, 20, 40, false, 1.6f, 0.8f},
            {"minecraft:fox", 6, 200, 40, 80, true, 1.6f, 0.8f},
            {"minecraft:frog", 6, 200, 40, 80, false, 2.0f, 0.0f},
            {"minecraft:frostbite", 6, 200, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:ghast", 8, 0, 40, 80, false, 1.6f, 0.8f},
            {"minecraft:goat", 6, 200, 40, 80, true, 1.0f, 0.8f},
            {"minecraft:guardian", 12, 100, 20, 40, true, 1.6f, 0.0f},
            {"minecraft:happy_ghast", 8, 0, 40, 80, false, 1.6f, 0.8f},
            {"minecraft:hoglin", 6, 200, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:horse", 6, 200, 40, 80, true, 1.2f, 0.0f},
            {"minecraft:husk", 6, 200, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:iron_golem", 6, 200, 20, 40, true, 1.6f, 0.0f},
            {"minecraft:llama", 6, 200, 40, 80, true, 1.2f, 0.8f},
            {"minecraft:mooshroom", 6, 200, 40, 80, true, 1.25f, 0.8f},
            {"minecraft:mule", 6, 200, 40, 80, true, 1.2f, 0.0f},
            {"minecraft:npc", 6, 200, 20, 40, false, 1.6f, 0.0f},
            {"minecraft:ocelot", 8, 200, 40, 80, false, 1.25f, 0.8f},
            {"minecraft:panda", 6, 200, 40, 80, true, 1.25f, 0.8f},
            {"minecraft:parched", 8, 200, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:parrot", 8, 200, 20, 40, false, 1.25f, 0.8f},
            {"minecraft:pig", 6, 200, 40, 80, true, 1.25f, 0.8f},
            {"minecraft:piglin", 8, 200, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:piglin_brute", 8, 200, 20, 40, true, 1.6f, 0.0f},
            {"minecraft:pillager", 8, 200, 20, 40, true, 1.6f, 0.8f},
            {"minecraft:polar_bear", 6, 200, 40, 80, true, 1.25f, 0.8f},
            {"minecraft:rabbit", 8, 200, 40, 80, false, 2.2f, 0.8f},
            {"minecraft:ravager", 8, 0, 40, 80, false, 1.6f, 0.8f},
            {"minecraft:sheep", 6, 200, 40, 80, true, 1.25f, 0.8f},
            {"minecraft:shulker", 6, 200, 20, 40, true, 1.6f, 0.0f},
            {"minecraft:silverfish", 8, 0, 40, 80, false, 1.6f, 0.8f},
            {"minecraft:skeleton", 8, 200, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:skeleton_horse", 6, 200, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:sniffer", 6, 200, 40, 80, true, 2.0f, 0.8f},
            {"minecraft:snow_golem", 6, 200, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:spider", 6, 200, 40, 80, true, 1.6f, 0.8f},
            {"minecraft:stray", 8, 200, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:strider", 6, 200, 40, 80, true, 1.1f, 0.0f},
            {"minecraft:tadpole", 6, 200, 40, 80, false, 2.0f, 0.0f},
            {"minecraft:trader_llama", 6, 200, 40, 80, true, 1.2f, 0.8f},
            {"minecraft:turtle", 6, 200, 40, 80, false, 1.2f, 0.0f},
            {"minecraft:vex", 6, 200, 20, 40, false, 1.6f, 0.8f},
            {"minecraft:villager", 8, 200, 20, 40, false, 0.6f, 0.8f},
            {"minecraft:villager_v2", 8, 200, 40, 80, false, 0.6f, 0.8f},
            {"minecraft:vindicator", 8, 200, 20, 40, false, 1.6f, 0.8f},
            {"minecraft:wandering_trader", 8, 200, 20, 40, true, 0.6f, 0.8f},
            {"minecraft:warden", 8, 0, 40, 80, true, 1.6f, 0.8f},
            {"minecraft:witch", 16, 200, 20, 40, true, 1.6f, 0.8f},
            {"minecraft:wither", 8, 200, 20, 40, true, 1.6f, 0.8f},
            {"minecraft:wither_skeleton", 8, 200, 20, 40, true, 1.6f, 0.0f},
            {"minecraft:wolf", 6, 200, 40, 80, false, 1.25f, 0.8f},
            {"minecraft:zoglin", 6, 200, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:zombie", 6, 200, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:zombie_horse", 6, 200, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:zombie_pigman", 6, 200, 40, 80, true, 1.6f, 0.0f},
            {"minecraft:zombie_villager", 6, 200, 20, 40, true, 1.6f, 0.0f},
            {"minecraft:zombie_villager_v2", 6, 200, 40, 80, true, 1.6f, 0.0f},
        };
        static constexpr BehaviorTuning fallback{"", 8, 200, 40, 80, true, 1.6f, 0.8f};
        auto it = std::ranges::lower_bound(entries, id, {}, &BehaviorTuning::id);
        return it != std::end(entries) && it->id == id ? *it : fallback;
    }
}
