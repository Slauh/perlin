#include "world/level/BetaContent.hpp"
#include "server/vanilla/CreativeCatalogData.hpp"
#include <cassert>
#include <iostream>

using namespace perlin::beta_content;

static_assert(Item("minecraft:diamond_sword") && Item("piston", 1) && Item("bed", 14));
static_assert(!Item("minecraft:bed", 3) && !Item("minecraft:diamond_spear"));
static_assert(!Item("minecraft:netherite_helmet") && !Item("minecraft:spruce_planks"));
static_assert(!Item("minecraft:spawn_egg") && !Item("minecraft:pig_spawn_egg"));
static_assert(!Item("addon:stone") && !Block("minecraft:command_block"));
static_assert(Block("minecraft:water") && !Block("minecraft:barrier"));
static_assert(Entity("minecraft:wolf") && Entity("minecraft:creeper"));
static_assert(!Entity("minecraft:enderman") && !Entity("minecraft:villager"));

int main() {
    using namespace perlin::server::creative_data;
    size_t count = 0, groups = 0;
    for (const auto& group : kGroups) {
        const auto first = count;
        for (size_t i = group.first; i < group.first + group.count; ++i) {
            const auto& spec = kItems[i];
            if (Item(spec.name, spec.meta)) {
                assert(!std::string_view(spec.name).ends_with("spawn_egg"));
                ++count;
            }
        }
        groups += count != first;
    }
    assert(count > 150 && count < 300);
    std::cout << count << " Beta entries in " << groups << " groups\n";
}
