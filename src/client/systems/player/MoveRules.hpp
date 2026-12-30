#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include <entt/entity/registry.hpp>

namespace perlin::physics {
    class World;
    struct State;
}

namespace perlin::movement {
    // The numbers of the Bedrock movement step that a plugin may change. The edition is not among them.
    enum class MoveRule : uint8_t {
        WalkSpeed,
        FlySpeed,
        Gravity,
        JumpVelocity,
        StepHeight,
        Slipperiness,
        ItemSlowdown,
        SneakFactor,
        SprintFactor,
        AirControl,
    };
    inline constexpr size_t kMoveRules = 10;

    template <class T> struct RuleTable {
        std::array<T, kMoveRules> values{};
        T& operator[](MoveRule rule) {
            return values[static_cast<size_t>(rule)];
        }
        const T& operator[](MoveRule rule) const {
            return values[static_cast<size_t>(rule)];
        }
        bool operator==(const RuleTable&) const = default;
    };
    using MoveValues = RuleTable<float>;
    // Empty entries stay as the game has them.
    using MoveTune = RuleTable<std::optional<float>>;

    inline constexpr MoveValues kUsualMoves{
        {0.1f, 0.05f, 0.08f, 0.42f, 0.5625f, 0.6f, 0.35f, 0.3f, 1.3f, 0.02f}};

    inline bool changes(const MoveTune& tune) {
        return std::ranges::any_of(tune.values, [](const auto& value) {
            return value.has_value();
        });
    }

    inline MoveValues tuned(MoveValues game, const MoveTune& tune) {
        for (size_t i = 0; i < kMoveRules; ++i)
            game.values[i] = tune.values[i].value_or(game.values[i]);
        return game;
    }

    // What the game itself uses for the orders of this tick.
    MoveValues readMoves(const entt::registry& actors, entt::entity actor);
    // Changes the orders of this tick. Sneaking and the use of an item slow the input before that.
    void tuneMoves(entt::registry& actors, entt::entity actor, const MoveValues& game, const MoveTune& tune);

    // The keys of a step that nobody pressed. Empty keys keep those of the player.
    struct MoveKeys {
        float forward = 0, strafe = 0;
        bool jump = false, sneak = false, sprint = false;
    };
    // The coming ticks of the actor. The actor itself does not move.
    std::vector<physics::State> foresee(const entt::registry& actors, entt::entity actor,
                                        const physics::World& world, const std::optional<MoveKeys>& keys,
                                        float yaw, size_t steps, const MoveValues& moves);
}
