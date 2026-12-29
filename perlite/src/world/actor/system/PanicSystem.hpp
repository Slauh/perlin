#pragma once
#include "world/actor/ai/BehaviorTuning.hpp"
#include "world/actor/ai/WalkTarget.hpp"
#include "world/actor/system/System.hpp"

#include <cmath>
#include <numbers>

namespace perlin::server::actor {
    inline void
    flee(Self<ReadWrite<Panicking>, Read<Position>, ReadWrite<Pace>,
              Maybe<Goal, Patience, LastAttacker, Flies, Swims>, Shape, Without<Decided>, Thinking>
             self,
         Change<Goal> goals, Change<Patience> patience, Change<Decided> decided, SharedWrite<Random> random,
         Shared<Level> level, Change<GroundPath> paths) {
        const auto [panic, position, pace] = *self;
        if (!level->server.config.Beta()) {
            if (panic.ticks > 40)
                panic.ticks = 40;
            if (panic.ticks % 8 == 0 || !self.has<Goal>() || !self.has<Patience>()) {
                const auto* def = self.find<Definition>();
                const auto* attacker = self.find<LastAttacker>();
                WalkQuery search{5,
                                 4,
                                 self.has<Flies>(),
                                 self.has<Swims>(),
                                 false,
                                 attacker ? level->player(attacker->player) : nullptr};
                if (def) {
                    if (auto destination = ChooseWalkTarget(*level, *random, position, bodyOf(self, self),
                                                            def->def->id, search)) {
                        paths.remove(self);
                        goals.put(self, *destination);
                        patience.put(self, {8});
                    } else if (panic.ticks == 40) {
                        goals.remove(self);
                        paths.remove(self);
                    }
                }
            }
            --panic.ticks;
            const auto* definition = self.find<Definition>();
            pace.speed *= TuningFor(definition ? definition->def->id : "").panicSpeed;
            decided.put(self);
            return;
        }
        --panic.ticks;
        if (!self.has<Goal>() || !self.has<Patience>()) {
            const double angle = random->between(0, 2 * std::numbers::pi);
            goals.put(self, {position.x + std::cos(angle) * 8, position.y, position.z + std::sin(angle) * 8});
            patience.put(self, {40});
        }
        pace.speed *= 1.6;
        decided.put(self);
    }

    inline void calmDown(Self<Read<Panicking>, Thinking> self, Change<Panicking> panics) {
        const auto [panic] = *self;
        if (panic.ticks <= 0) {
            panics.remove(self);
        }
    }
}
