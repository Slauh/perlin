#pragma once
#include "util/Ecs.hpp"
#include <entt/entity/handle.hpp>

namespace perlin::interaction {
    struct BetaAttack {
        int elapsed = 0;
        bool held = false;
        bool pressed = false;
        bool repeat = false;
    };

    // Beta polls held clicks every quarter second, independently of mining progress.
    inline void repeatBetaAttack(ecs::Query<ecs::ReadWrite<BetaAttack>> players) {
        for (auto [actor, attack] : players.each()) {
            attack.repeat = false;
            if (!attack.held || attack.pressed) {
                attack.elapsed = 0;
            } else if (++attack.elapsed == 5) {
                attack.elapsed = 0;
                attack.repeat = true;
            }
        }
    }

    inline bool betaAttackDue(entt::handle actor, bool held, bool pressed) {
        auto& attack = actor.get_or_emplace<BetaAttack>();
        attack.held = held;
        attack.pressed = pressed;
        ecs::system<repeatBetaAttack>(*actor.registry());
        return attack.repeat;
    }

    struct BetaBreath {
        bool submerged = false;
        int air = 300;
    };

    inline void breatheBeta(ecs::Query<ecs::ReadWrite<BetaBreath>> players) {
        for (auto [actor, breath] : players.each()) {
            if (!breath.submerged)
                breath.air = 300;
            else if (--breath.air <= -20)
                breath.air = 0;
        }
    }
}
