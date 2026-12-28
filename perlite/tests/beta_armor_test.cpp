#include "server/player/BetaArmor.hpp"
#include "world/level/levelgen/bedrock/Random.hpp"
#include <cassert>

using namespace perlin::server;
int main() {
    constexpr std::string_view materials[]{"leather_", "chainmail_", "iron_", "diamond_", "golden_"};
    bedrock::LegacyRandom rng(90123);
    uint32_t hash = 1;
    for (int n = 0; n < 1024; ++n) {
        beta::Armor armor;
        for (int slot = 0; slot < 4; ++slot) {
            const int type = rng.NextInt(6);
            if (type == 5)
                continue;
            const int maximum = beta::ArmorDurability(materials[type], slot);
            armor.Add(slot, maximum, rng.NextInt(maximum + 1));
        }
        hash = hash * 31 + armor.Value();
    }
    // Matched against the supplied server's inventory calculation, fx.g().
    assert(int32_t(hash) == -2083791397);
    beta::Armor armor;
    for (int slot = 0; slot < 4; ++slot)
        armor.Add(slot, beta::ArmorDurability(materials[3], slot), 0);
    int remainder = 0;
    for (int n = 0; n < 4; ++n)
        assert(armor.Damage(1, remainder) == 0);
    assert(armor.Damage(1, remainder) == 1 && remainder == 0);
}
