#pragma once
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>

namespace perlin {
    struct ArmorTrim {
        std::string material, pattern;

        bool Empty() const {
            return material.empty() || pattern.empty();
        }
        bool operator==(const ArmorTrim&) const = default;
    };

    struct TrimMaterial {
        std::string_view id, item;
        char formatCode;
        uint32_t javaColor;
    };

    inline constexpr TrimMaterial kTrimMaterials[] = {
        {"amethyst", "amethyst_shard", 'u', 0x9A5CC6}, {"copper", "copper_ingot", 'n', 0xB4684D},
        {"diamond", "diamond", 's', 0x6EECD2},         {"emerald", "emerald", 'q', 0x11A036},
        {"gold", "gold_ingot", 'p', 0xDEB12D},         {"iron", "iron_ingot", 'i', 0xECECEC},
        {"lapis", "lapis_lazuli", 't', 0x416E97},      {"netherite", "netherite_ingot", 'j', 0x625859},
        {"quartz", "quartz", 'h', 0xE3D4C4},           {"redstone", "redstone", 'm', 0x971607},
        {"resin", "resin_brick", 'v', 0xFC7812},
    };

    constexpr std::string_view WithoutMinecraft(std::string_view id) {
        constexpr std::string_view space = "minecraft:";
        return id.starts_with(space) ? id.substr(space.size()) : id;
    }

    constexpr const TrimMaterial* FindTrimMaterial(std::string_view id) {
        const auto* found = std::ranges::find(kTrimMaterials, id, &TrimMaterial::id);
        return found == std::end(kTrimMaterials) ? nullptr : found;
    }

    // The material that an ingot or crystal gives, or nothing.
    constexpr std::string_view TrimMaterialOf(std::string_view item) {
        const auto* found = std::ranges::find(kTrimMaterials, WithoutMinecraft(item), &TrimMaterial::item);
        return found == std::end(kTrimMaterials) ? std::string_view() : found->id;
    }

    // The pattern that a smithing template gives, or nothing.
    constexpr std::string_view TrimPatternOf(std::string_view item) {
        constexpr std::string_view suffix = "_armor_trim_smithing_template";
        item = WithoutMinecraft(item);
        return item.ends_with(suffix) ? item.substr(0, item.size() - suffix.size()) : std::string_view();
    }

    // A trim of the armour's own material uses darker colours, or it could not be seen.
    inline std::string TrimPalette(std::string_view armor, std::string_view material) {
        armor = WithoutMinecraft(armor);
        const std::string_view own = material == "gold" ? "golden" : material;
        std::string palette(material);
        if (armor.starts_with(own) && armor.substr(own.size()).starts_with('_'))
            palette += "_darker";
        return palette;
    }

    // Bedrock compares the item that repairs the armour, and iron repairs chainmail. Its icons do not.
    inline std::string WornTrimPalette(std::string_view armor, std::string_view material, bool java) {
        const bool chainmail = WithoutMinecraft(armor).starts_with("chainmail_");
        return !java && chainmail && material == "iron" ? "iron_darker" : TrimPalette(armor, material);
    }
}
