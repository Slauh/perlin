#pragma once
#include <algorithm>
#include <array>
#include <string_view>

namespace perlin::server::beta {
    // Helmet, chestplate, leggings, boots. Material changes lifetime only.
    constexpr int ArmorDurability(std::string_view name, int slot) {
        constexpr std::array<int, 4> base{11, 16, 15, 13};
        if (name.starts_with("minecraft:"))
            name.remove_prefix(10);
        const int tier = name.starts_with("leather_") ? 0
                         : name.starts_with("chainmail_") || name.starts_with("golden_") ? 1
                         : name.starts_with("iron_") ? 2
                         : name.starts_with("diamond_") ? 3 : -1;
        return tier < 0 || unsigned(slot) >= base.size() ? 0 : (base[slot] * 3) << tier;
    }

    struct Armor {
        int points = 0, remaining = 0, capacity = 0;

        constexpr void Add(int slot, int maximum, int damage) {
            constexpr std::array<int, 4> protection{3, 8, 6, 3};
            if (!maximum)
                return;
            points += protection[slot];
            capacity += maximum;
            remaining += std::max(0, maximum - damage);
        }

        constexpr int Value() const {
            return capacity ? 1 + (points - 1) * remaining / capacity : 0;
        }

        constexpr int Damage(int hit, int& remainder) const {
            const int scaled = hit * (25 - Value()) + remainder;
            remainder = scaled % 25;
            return scaled / 25;
        }
    };
}
