#pragma once
#include "client/features/mods/ModActorRules.hpp"
#include "client/systems/player/MoveRules.hpp"
#include "perlin/abi.hpp"

#include <optional>
#include <string_view>

// Movement and flight that a plugin asks for, without the running client.
namespace perlin::mods {
    inline abi::MovementRules ToRules(const movement::MoveValues& moves, bool javaConnection) {
        using enum movement::MoveRule;
        abi::MovementRules out;
        out.java = javaConnection;
        out.walkSpeed = moves[WalkSpeed];
        out.flySpeed = moves[FlySpeed];
        out.gravity = moves[Gravity];
        out.jumpVelocity = moves[JumpVelocity];
        out.stepHeight = moves[StepHeight];
        out.slipperiness = moves[Slipperiness];
        out.itemSlowdown = moves[ItemSlowdown];
        out.sneakFactor = moves[SneakFactor];
        out.sprintFactor = moves[SprintFactor];
        out.airControl = moves[AirControl];
        return out;
    }

    inline movement::MoveValues ToValues(const abi::MovementRules& rules) {
        return {{rules.walkSpeed, rules.flySpeed, rules.gravity, rules.jumpVelocity, rules.stepHeight,
                 rules.slipperiness, rules.itemSlowdown, rules.sneakFactor, rules.sprintFactor,
                 rules.airControl}};
    }

    inline bool GoodRules(const abi::MovementRules& rules) {
        constexpr movement::MoveValues lowest{{0, 0, -1, 0, 0, 0.01f, 0, 0, 0, 0}};
        constexpr movement::MoveValues highest{{10, 10, 1, 10, 16, 1.09f, 1, 1, 10, 10}};
        const auto values = ToValues(rules);
        for (size_t i = 0; i < movement::kMoveRules; ++i)
            if (!Finite(values.values[i]) || values.values[i] < lowest.values[i] ||
                values.values[i] > highest.values[i])
                return false;
        return true;
    }

    // The edition of the connection alone decides which movement runs. Whatever a plugin writes into
    // `java` is dropped here: a tune has no place for it, and a Java connection takes no tune at all.
    inline std::optional<movement::MoveTune> TuneFor(const abi::MovementRules& wanted,
                                                     const movement::MoveValues& game, bool javaConnection) {
        if (javaConnection)
            return std::nullopt;
        const auto values = ToValues(wanted);
        movement::MoveTune out;
        for (size_t i = 0; i < movement::kMoveRules; ++i)
            if (values.values[i] != game.values[i])
                out.values[i] = values.values[i];
        return out;
    }

    struct Launch {
        std::string_view type;
        float power = 0;
        float pitchOffset = 0; // in degrees, up is negative
        float drop = 0;        // how far below the eyes it starts
    };

    // The speeds are those of the public Bedrock behaviour files and of the Java items.
    // Empty for an item that is not thrown, or while the pull is too weak for a shot.
    inline std::optional<Launch> LaunchOf(std::string_view item, float charge, bool java) {
        if (const size_t colon = item.find(':'); colon != std::string_view::npos)
            item.remove_prefix(colon + 1);
        if (item == "bow") {
            const float pull = std::min((charge * charge + 2.0f * charge) / 3.0f, 1.0f);
            if (pull < 0.1f)
                return std::nullopt;
            return Launch{"minecraft:arrow", 3.0f * pull, 0, 0.1f};
        }
        if (item == "crossbow" || item == "arrow")
            return Launch{"minecraft:arrow", item == "arrow" ? 3.0f : 3.15f, 0, 0.1f};
        if (item == "snowball")
            return Launch{"minecraft:snowball", 1.5f, 0, 0.1f};
        if (item == "egg" || item == "blue_egg" || item == "brown_egg")
            return Launch{"minecraft:egg", 1.5f, 0, java ? 0.1f : 0.0f};
        if (item == "ender_pearl")
            return Launch{"minecraft:ender_pearl", 1.5f, 0, java ? 0.1f : 0.0f};
        if (item == "splash_potion" || item == "lingering_potion")
            return Launch{item == "splash_potion" ? "minecraft:splash_potion" : "minecraft:lingering_potion",
                          0.5f, -20.0f, java ? 0.1f : 0.0f};
        if (item == "experience_bottle")
            return Launch{"minecraft:xp_bottle", java ? 0.7f : 0.5f, -20.0f, java ? 0.1f : 0.0f};
        if (item == "trident")
            return Launch{"minecraft:thrown_trident", java ? 2.5f : 4.0f, 0, 0.1f};
        if (item == "wind_charge")
            return Launch{"minecraft:wind_charge_projectile", 1.5f, 0, 0};
        return std::nullopt;
    }
}
