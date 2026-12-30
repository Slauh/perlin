#include "world/level/block/BlockTurn.hpp"

#include "world/level/block/BlockCatalog.hpp"
#include "world/level/block/Blocks.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace perlin::server {
    namespace {
        constexpr std::array<std::string_view, 4> kSides{"north", "east", "south", "west"};

        // One quarter turn of a number: entry i is what i becomes.
        struct NumberTurn {
            std::string_view property;
            std::array<int8_t, 10> after;
        };
        constexpr NumberTurn kNumbers[] = {
            {"facing_direction", {0, 1, 5, 4, 2, 3, 6, 7, 8, 9}},
            {"weirdo_direction", {2, 3, 1, 0, 4, 5, 6, 7, 8, 9}},
            {"rail_direction", {1, 0, 5, 4, 2, 3, 7, 8, 9, 6}},
            {"coral_direction", {2, 3, 1, 0, 4, 5, 6, 7, 8, 9}},
            {"coral_fan_direction", {1, 0, 2, 3, 4, 5, 6, 7, 8, 9}},
            {"huge_mushroom_bits", {0, 3, 6, 9, 2, 5, 8, 1, 4, 7}},
            {"rotation", {1, 2, 3, 0, 4, 5, 6, 7, 8, 9}},
        };
        // Texts that name one side, or two.
        constexpr std::string_view kNamesSides[] = {"minecraft:cardinal_direction",
                                                    "minecraft:facing_direction",
                                                    "minecraft:block_face",
                                                    "torch_facing_direction",
                                                    "lever_direction",
                                                    "orientation"};
        constexpr std::string_view kSideFlags[] = {"wall_connection_type_", "minecraft:connection_"};

        int TurnNumber(std::string_view block, std::string_view property, int value) {
            if (property == "ground_sign_direction")
                return (value + 4) % 16;
            // Bits for south, west, north and east, in this order.
            if (property == "vine_direction_bits")
                return ((value << 1) | (value >> 3)) & 15;
            if (property == "multi_face_direction_bits")
                return (value & 3) | ((((value >> 2) << 1) | (value >> 5)) & 15) << 2;
            if (property == "direction") {
                if (!block.ends_with("trapdoor"))
                    return value < 4 ? (value + 1) % 4 : value;
                property = "weirdo_direction";
            }
            const auto known = std::ranges::find(kNumbers, property, &NumberTurn::property);
            return known == std::end(kNumbers) || value < 0 || value > 9
                       ? value
                       : known->after[static_cast<size_t>(value)];
        }

        // Turns every side that a text names, as in west_up or down_east_west.
        std::string TurnText(std::string_view property, const std::string& value) {
            if (property == "pillar_axis" || property == "portal_axis")
                return value == "x" ? "z" : value == "z" ? "x" : value;
            if (property == "lever_direction" && value.ends_with("_east_west"))
                return value.substr(0, value.find('_')) + "_north_south";
            if (property == "lever_direction" && value.ends_with("_north_south"))
                return value.substr(0, value.find('_')) + "_east_west";
            if (!std::ranges::contains(kNamesSides, property))
                return value;
            std::string out;
            for (size_t at = 0; at <= value.size();) {
                const size_t end = std::min(value.find('_', at), value.size());
                const std::string word = value.substr(at, end - at);
                const auto side = std::ranges::find(kSides, word);
                out += (at ? "_" : "") +
                       (side == kSides.end()
                            ? word
                            : std::string(kSides[static_cast<size_t>(side - kSides.begin() + 1) % 4]));
                at = end + 1;
            }
            return out;
        }

        // What says the same about the next side clockwise, for a property about one side.
        std::optional<std::string> NextSide(std::string_view property) {
            for (const std::string_view start : kSideFlags) {
                if (!property.starts_with(start))
                    continue;
                const auto side = std::ranges::find(kSides, property.substr(start.size()));
                if (side != kSides.end())
                    return std::string(start) +
                           std::string(kSides[static_cast<size_t>(side - kSides.begin() + 1) % 4]);
            }
            return std::nullopt;
        }

        StateList TurnOnce(const std::string& name, const StateList& states) {
            StateList out;
            out.reserve(states.size());
            for (const auto& [property, value] : states) {
                if (auto next = NextSide(property)) {
                    out.emplace_back(std::move(*next), value);
                } else if (const auto* number = std::get_if<int32_t>(&value)) {
                    out.emplace_back(property, int32_t{TurnNumber(name, property, *number)});
                } else if (const auto* text = std::get_if<std::string>(&value)) {
                    out.emplace_back(property, TurnText(property, *text));
                } else {
                    // Some two-way properties are kept as bits.
                    const bool bit = std::get<bool>(value);
                    out.emplace_back(property, TurnNumber(name, property, bit ? 1 : 0) == 1);
                }
            }
            return out;
        }
    }

    uint16_t TurnBlock(uint16_t block, int quarters) {
        quarters = ((quarters % 4) + 4) % 4;
        const auto& registry = BlockRegistry::Instance();
        const StateList& states = registry.States(block);
        if (quarters == 0 || states.empty())
            return block;
        const std::string& name = registry.Name(block);
        StateList turned = states;
        for (int i = 0; i < quarters; ++i)
            turned = TurnOnce(name, turned);
        std::ranges::sort(turned, {}, &StateList::value_type::first);
        const int32_t hash = BlockNetworkHash(name, turned);
        const auto& catalog = BlockCatalog::Instance();
        return catalog.KnownHash(hash) ? catalog.RegistryId(hash) : block;
    }
}
