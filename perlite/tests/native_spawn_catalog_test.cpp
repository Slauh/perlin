#include "world/level/levelgen/bedrock/SpawnRules.hpp"
#include "world/actor/mob/NativeMobRules.hpp"
#include <iostream>
using namespace perlin::server;
using namespace perlin::server::bedrock;
int main() {
    SpawnRules rules;
    const auto can = [&](const char* type, int biome, std::string_view ground, int light, bool surface = true,
                         bool water = false, int y = 64, int diff = 2) {
        SpawnRules::Context c{biome, y, light, diff, surface, water, ground};
        for (auto i : rules.Candidates(biome))
            if (rules.At(i).type == type && rules.At(i).Matches(c))
                return true;
        return false;
    };
    if (rules.Size() < 35)
        return 1;
    if (!can("minecraft:rabbit", 2, "minecraft:sand", 15) ||
        !can("minecraft:rabbit", 2, "minecraft:grass_block", 7) ||
        can("minecraft:rabbit", 2, "minecraft:sandstone", 15) ||
        can("minecraft:rabbit", 2, "minecraft:sand", 6) ||
        can("minecraft:rabbit", 1, "minecraft:grass_block", 15) ||
        !can("minecraft:rabbit", 185, "minecraft:snow_layer", 7) ||
        !can("minecraft:rabbit", 5, "minecraft:grass_block", 7) ||
        !can("minecraft:rabbit", 192, "minecraft:grass_block", 7))
        return 2;
    if (!can("minecraft:mooshroom", 14, "minecraft:mycelium", 15) ||
        can("minecraft:cow", 14, "minecraft:grass_block", 15))
        return 3;
    if (can("minecraft:zombie", 14, "minecraft:mycelium", 0) ||
        can("minecraft:zombie", 190, "minecraft:stone", 0, false))
        return 4;
    if (!can("minecraft:horse", 1, "minecraft:grass_block", 15) ||
        can("minecraft:horse", 2, "minecraft:sand", 15))
        return 5;
    if (!can("minecraft:bat", 1, "minecraft:stone", 0, false, false, 0) ||
        can("minecraft:bat", 1, "minecraft:grass_block", 0, true, false, 64))
        return 6;
    if (!can("minecraft:cod", 0, "minecraft:water", 15, true, true, 50) ||
        can("minecraft:cod", 40, "minecraft:water", 15, true, true, 50))
        return 7;
    if (!can("minecraft:glow_squid", 187, "minecraft:water", 0, false, true, 0) ||
        can("minecraft:glow_squid", 187, "minecraft:water", 15, false, true, 0))
        return 8;
    if (!can("minecraft:drowned", 7, "minecraft:water", 0, true, true, 50) ||
        can("minecraft:drowned", 7, "minecraft:water", 0, true, true, 50, 0))
        return 9;
    if (can("minecraft:cow", 186, "minecraft:grass_block", 15) ||
        can("minecraft:sheep", 1, "minecraft:podzol", 15) ||
        !can("minecraft:sheep", 186, "minecraft:grass_block", 7) ||
        !can("minecraft:pig", 192, "minecraft:grass_block", 7) ||
        can("minecraft:chicken", 192, "minecraft:grass_block", 15))
        return 12;
    if (!can("minecraft:parrot", 21, "minecraft:grass_block", 7) ||
        can("minecraft:parrot", 21, "minecraft:jungle_leaves", 15) ||
        can("minecraft:ocelot", 21, "minecraft:podzol", 15) ||
        !can("minecraft:goat", 184, "minecraft:snow", 15) ||
        can("minecraft:goat", 3, "minecraft:stone", 15) || !can("minecraft:fox", 32, "minecraft:podzol", 7) ||
        can("minecraft:horse", 1, "minecraft:podzol", 15) ||
        !can("minecraft:wolf", 4, "minecraft:grass_block", 15) ||
        can("minecraft:wolf", 27, "minecraft:grass_block", 15) ||
        !can("minecraft:polar_bear", 46, "minecraft:ice", 15) ||
        can("minecraft:polar_bear", 46, "minecraft:stone", 15))
        return 13;
    const auto mobs = NativeMobRules();
    if (mobs.at("minecraft:slime").sizes.size() != 3 || mobs.at("minecraft:slime").sizes[0].health != 1 ||
        mobs.at("minecraft:magma_cube").sizes[2].variant != 4 ||
        mobs.at("minecraft:horse").animal.growTicks != 24000 ||
        mobs.at("minecraft:rabbit").variants.size() != 6)
        return 11;
    std::cout << rules.Size() << " spawn conditions, " << mobs.size() << " mob metadata entries passed\n";
}
