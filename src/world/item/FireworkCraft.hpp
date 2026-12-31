#pragma once

#include "util/Nbt.hpp"
#include <algorithm>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace perlin::fireworkcraft {
    inline std::vector<uint8_t> Star(std::span<const uint8_t> dyes, uint8_t shape, bool trail, bool flicker) {
        if (dyes.empty() || dyes.size() > 8)
            return {};
        constexpr uint32_t colors[] = {0x1d1d21, 0xb02e26, 0x5e7c16, 0x835432, 0x3c44aa, 0x8932b8,
                                       0x169c9c, 0x9d9d97, 0x474f52, 0xf38baa, 0x80c71f, 0xfed83d,
                                       0x3ab3da, 0xc74ebd, 0xf9801d, 0xf0f0f0};
        auto root = nbt::Value::Make(nbt::Compound);
        auto data = nbt::Value::Make(nbt::Compound);
        auto color = nbt::Value::Make(nbt::ByteArray);
        uint32_t red = 0, green = 0, blue = 0;
        for (auto dye : dyes) {
            color.bytes.push_back(dye);
            const auto rgb = colors[dye & 15];
            red += rgb >> 16;
            green += (rgb >> 8) & 255;
            blue += rgb & 255;
        }
        const auto count = static_cast<uint32_t>(dyes.size());
        data.Set("FireworkColor", std::move(color));
        data.Set("FireworkFade", nbt::Value::Make(nbt::ByteArray));
        data.SetByte("FireworkType", shape);
        data.SetByte("FireworkTrail", trail);
        data.SetByte("FireworkFlicker", flicker);
        root.Set("FireworksItem", std::move(data));
        root.SetInt("customColor", static_cast<int32_t>(0xff000000u | ((red / count) << 16) |
                                                        ((green / count) << 8) | (blue / count)));
        std::vector<uint8_t> bytes;
        nbt::Write(root, nbt::Encoding::LittleEndian, bytes);
        return bytes;
    }

    inline std::vector<uint8_t> Star(uint8_t dye, uint8_t shape = 0, bool trail = false,
                                     bool flicker = false) {
        return Star(std::span(&dye, 1), shape, trail, flicker);
    }

    struct StarIngredients {
        std::vector<uint8_t> dyes;
        std::optional<nbt::Value> original;
        uint8_t shape = 0;
        bool trail = false, flicker = false;

        bool Add(std::string_view name, int count, std::span<const uint8_t> extra) {
            if (count < 1 || count > 9)
                return false;
            if (name == "minecraft:firework_star") {
                if (original || !nbt::Read(extra, nbt::Encoding::LittleEndian, original.emplace()))
                    return false;
            } else if (name == "minecraft:diamond")
                trail = true;
            else if (name == "minecraft:glowstone_dust")
                flicker = true;
            else if (name == "minecraft:fire_charge")
                shape = 1;
            else if (name == "minecraft:gold_nugget")
                shape = 2;
            else if (name == "minecraft:feather")
                shape = 4;
            else if (name.ends_with("_head") || name.ends_with("skull"))
                shape = 3;
            else if (name != "minecraft:gunpowder") {
                constexpr std::string_view colors[] = {
                    "black", "red",  "green", "brown",  "blue",       "purple",  "cyan",   "light_gray",
                    "gray",  "pink", "lime",  "yellow", "light_blue", "magenta", "orange", "white"};
                if (!name.starts_with("minecraft:") || !name.ends_with("_dye"))
                    return false;
                const auto it =
                    std::ranges::find(colors, std::string_view(name).substr(10, name.size() - 14));
                if (it == std::end(colors) || dyes.size() + count > 8)
                    return false;
                dyes.insert(dyes.end(), count, static_cast<uint8_t>(it - colors));
            }
            return true;
        }

        bool Finish(uint16_t& meta, std::vector<uint8_t>& bytes) const {
            if (dyes.empty())
                return false;
            if (!original) {
                meta = dyes.front();
                bytes = Star(dyes, shape, trail, flicker);
                return true;
            }
            auto tag = *original;
            auto* explosion = tag.Find("FireworksItem");
            const auto* colors = explosion ? explosion->Find("FireworkColor") : nullptr;
            if (!colors || colors->type != nbt::ByteArray || colors->bytes.empty())
                return false;
            auto fade = nbt::Value::Make(nbt::ByteArray);
            fade.bytes.assign(dyes.begin(), dyes.end());
            explosion->Set("FireworkFade", std::move(fade));
            meta = colors->bytes.front();
            bytes.clear();
            nbt::Write(tag, nbt::Encoding::LittleEndian, bytes);
            return true;
        }
    };

    inline void AddStar(std::vector<uint8_t>& rocket, std::span<const uint8_t> star) {
        nbt::Value tag, source;
        if (!nbt::Read(rocket, nbt::Encoding::LittleEndian, tag) ||
            !nbt::Read(star, nbt::Encoding::LittleEndian, source))
            return;
        auto* data = tag.Find("Fireworks");
        auto* list = data ? data->Find("Explosions") : nullptr;
        const auto* explosion = source.Find("FireworksItem");
        if (!list || !explosion || explosion->type != nbt::Compound || list->list.size() >= 7)
            return;
        list->listType = nbt::Compound;
        list->list.push_back(*explosion);
        rocket.clear();
        nbt::Write(tag, nbt::Encoding::LittleEndian, rocket);
    }

}
