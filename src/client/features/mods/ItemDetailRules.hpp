#pragma once
#include "perlin/abi.hpp"
#include "util/JsonValue.hpp"
#include "world/item/ItemDefinition.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// What plugins learn about a stack from its tag and from the item table. No game state is read here.
namespace perlin::mods {
    // The tag of a stack as network NBT, from little-endian or from the big-endian NBT of Java.
    std::optional<std::vector<uint8_t>> NetworkTag(std::span<const uint8_t> tag, bool java);
    json::Value TagJson(const std::vector<uint8_t>& networkTag);

    // Fills everything that only the tag knows.
    void ReadTagDetails(const json::Value& tag, abi::ItemDetails& out);
    std::vector<abi::ContainerStack> ReadStacks(const json::Value* list);
    abi::BlockEntityDetails ReadBlockEntity(const json::Value& nbt);

    // The id as "minecraft:name", empty when it is not a name.
    std::string ItemId(std::string_view name);
    abi::ItemTraits TraitsOf(std::string_view id, const items::ItemDefinition& rules);
    // "Feather Falling" as "feather_falling".
    std::string EnchantmentKey(std::string_view label);
}
