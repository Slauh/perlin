#pragma once
#include "world/inventory/ItemNbt.hpp"
#include "world/item/FireworkCraft.hpp"
#include <algorithm>
#include <cmath>
#include <span>

namespace perlin::server::fireworks {
    inline std::vector<uint8_t> PlainRocket(int flight) {
        auto root = nbt::Value::Make(nbt::Compound);
        auto data = nbt::Value::Make(nbt::Compound);
        data.SetByte("Flight", static_cast<int8_t>(flight));
        auto explosions = nbt::Value::Make(nbt::List);
        explosions.listType = nbt::Compound;
        data.Set("Explosions", std::move(explosions));
        root.Set("Fireworks", std::move(data));
        std::vector<uint8_t> bytes;
        nbt::Write(root, nbt::Encoding::LittleEndian, bytes);
        return bytes;
    }

    using fireworkcraft::Star;

    struct StarIngredients : fireworkcraft::StarIngredients {
        bool Add(const ItemStack& item, int count) {
            return fireworkcraft::StarIngredients::Add(ItemNameOf(item.networkId), count, item.extraNbt);
        }
        bool Finish(ItemStack& output) const {
            return fireworkcraft::StarIngredients::Finish(output.meta, output.extraNbt);
        }
    };

    inline void AddStar(ItemStack& rocket, const ItemStack& star) {
        fireworkcraft::AddStar(rocket.extraNbt, star.extraNbt);
    }

    inline std::vector<uint8_t> CreativeTag(std::string_view item) {
        if (item == "minecraft:firework_rocket")
            return PlainRocket(1);
        if (item == "minecraft:firework_star")
            return Star(0);
        return {};
    }

    struct Spec {
        int flight = 1, stars = 0;
    };
    inline Spec Read(const ItemStack& rocket) {
        Spec result;
        const auto tag = ItemTag(rocket);
        const auto* data = tag.Find("Fireworks");
        if (!data || data->type != nbt::Compound)
            return result;
        result.flight = static_cast<int>(std::clamp<int64_t>(data->Int("Flight", 1), 0, 3));
        const auto* explosions = data->Find("Explosions");
        if (explosions && explosions->type == nbt::List && explosions->listType == nbt::Compound)
            result.stars = static_cast<int>(std::min<size_t>(7, explosions->list.size()));
        return result;
    }
    // Until measured against BDS, these are conservative approximations of the timed rocket burst.
    inline int Lifetime(Spec s, int a, int b) {
        return 10 * (1 + s.flight) + std::clamp(a, 0, 5) + std::clamp(b, 0, 6);
    }
    inline float Damage(Spec s, double distance) {
        if (s.stars <= 0 || !std::isfinite(distance) || distance >= 5)
            return 0;
        return static_cast<float>((5 + 2 * s.stars) * std::sqrt(std::max(0.0, 1.0 - distance / 5.0)));
    }
}
