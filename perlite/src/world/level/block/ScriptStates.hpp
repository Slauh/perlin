#pragma once
#include "world/level/block/Blocks.hpp"

#include <algorithm>
#include <string_view>

namespace perlin::server {
    // Script permutations expose compatibility keys that are absent from network hashes.
    inline StateList ScriptProperties(std::string_view name, const StateList& states) {
        StateList extra;
        if (!name.starts_with("minecraft:"))
            return extra;
        name.remove_prefix(10);
        auto add = [&](std::string_view key, StateValue value) {
            extra.emplace_back(std::string(key), std::move(value));
        };
        if (name == "stone" || name == "granite" || name == "andesite" || name == "diorite")
            add("stone_type", std::string(name));
        else if (name == "dirt")
            add("dirt_type", std::string("normal"));
        else if (name == "purpur_block" || name == "purpur_pillar")
            add("chisel_type", std::string(name == "purpur_block" ? "default" : "lines"));
        else if (name == "magenta_stained_glass")
            add("color", std::string("magenta"));
        else if (name == "purpur_slab") {
            add("stone_slab_type_2", std::string("purpur"));
            for (const auto& [key, value] : states)
                if (key == "minecraft:vertical_half")
                    add("top_slot_bit", StateText(value) == "top");
        } else if (name == "chest" || name == "trapped_chest") {
            for (const auto& [key, value] : states)
                if (key == "minecraft:cardinal_direction") {
                    const auto face = StateText(value);
                    add("facing_direction", int32_t(face == "north"   ? 2
                                                    : face == "south" ? 3
                                                    : face == "west"  ? 4
                                                                      : 5));
                }
        }
        return extra;
    }

    inline StateList ScriptStates(uint16_t block) {
        const auto& registry = BlockRegistry::Instance();
        auto states = registry.States(block);
        auto extra = ScriptProperties(registry.Name(block), states);
        for (auto& property : extra)
            if (std::ranges::find(states, property.first, &StateList::value_type::first) == states.end())
                states.push_back(std::move(property));
        return states;
    }
}
