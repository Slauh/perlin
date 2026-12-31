#pragma once
#include "world/actor/ai/BehaviorTuning.hpp"
#include "world/actor/ai/WalkTarget.hpp"
#include "world/actor/system/System.hpp"

#include <cmath>
#include <numbers>

namespace perlin::server::actor {
    inline void rest(Self<ReadWrite<Velocity>, Has<Creature>, Without<Target>,
                          Maybe<Sitting, Tamed, Grazing, Panicking>, Thinking>
                         self,
                     Change<Panicking> panics, Change<Goal> goals, Change<GroundPath> paths,
                     Change<Decided> decided) {
        const auto [velocity] = *self;
        const bool sits = self.has<Sitting>();
        if (sits && self.has<Tamed>()) {
            panics.remove(self);
        }
        if (self.has<Panicking>() || !(sits || self.has<Grazing>())) {
            return;
        }
        goals.remove(self);
        paths.remove(self);
        velocity.x = velocity.z = 0;
        decided.put(self);
    }

    inline void stroll(Self<Read<Strolls>, Read<Position>, Without<Decided, Target>,
                            Maybe<Goal, Patience, Flies, Swims, Hostile, Perches, FleesSun>, Shape, Thinking>
                           self,
                       Change<Goal> goals, Change<Patience> patience, SharedWrite<Random> random,
                       Shared<Level> level) {
        const auto [strolls, position] = *self;
        if (self.has<Goal>() && self.has<Patience>()) {
            return;
        }
        goals.remove(self);
        if (strolls.interval > 0 && !random->oneIn(strolls.interval)) {
            return;
        }
        if (!level->server.config.Beta()) {
            const auto* def = self.find<Definition>();
            if (!def)
                return;
            const bool perches = self.has<Perches>();
            WalkQuery query{perches ? 15 : 10, 7, self.has<Flies>() && !perches, self.has<Swims>(),
                            self.has<Hostile>()};
            query.perching = perches;
            query.covered = self.has<FleesSun>() && level->day() &&
                            underCover(*level, position.x, position.y, position.z);
            if (auto destination =
                    ChooseWalkTarget(*level, *random, position, bodyOf(self, self), def->def->id, query)) {
                goals.put(self, *destination);
                patience.put(self, {120});
            }
            return;
        }
        const double angle = random->between(0, 2 * std::numbers::pi);
        const double distance = 3 + random->below(8);
        const bool changesHeight = self.has<Flies>() || self.has<Swims>();
        const double y = position.y + (changesHeight ? random->below(7) - 3 : 0);
        goals.put(self,
                  {position.x + std::cos(angle) * distance, y, position.z + std::sin(angle) * distance});
        patience.put(self, {120});
    }

    struct IdleLook {
        uint64_t player;
        uint64_t until;
        float yaw;
    };

    inline void glanceAtPlayer(Self<ReadWrite<Rotation>, Read<Position>, Read<Age>, Has<Creature>, Shape,
                                    Maybe<Goal, Decided, Target, IdleLook>, Thinking>
                                   self,
                               Shared<Level> level, SharedWrite<Random> random, Change<IdleLook> looks) {
        const auto [rotation, position, age] = *self;
        const auto* current = self.find<IdleLook>();
        if (self.has<Goal>() || self.has<Decided>() || self.has<Target>()) {
            if (current)
                looks.remove(self);
            return;
        }
        if (level->server.config.Beta()) {
            if (age.ticks % 40 != 0)
                return;
            const Session* player = level->nearest(position, 8.0);
            if (player && random->oneIn(3))
                rotation.headYaw =
                    static_cast<float>(std::atan2(-(player->X() - position.x), player->Z() - position.z) *
                                       180.0 / std::numbers::pi);
            return;
        }
        const auto* definition = self.find<Definition>();
        const auto& tuning = TuningFor(definition ? definition->def->id : "");
        const auto eligible = [](const Session& player) {
            return !player.Spectator() && !player.Dead();
        };
        const uint64_t now = age.ticks;
        const Session* player = nullptr;
        float yaw = rotation.yaw;
        float pitch = 0;
        if (current) {
            if (now >= current->until) {
                looks.remove(self);
                return;
            }
            if (current->player) {
                player = level->player(current->player);
                if (!player || !eligible(*player)) {
                    looks.remove(self);
                    return;
                }
                const double dx = player->X() - position.x, dy = player->Y() - kEyeHeight - position.y,
                             dz = player->Z() - position.z;
                if (dx * dx + dy * dy + dz * dz > tuning.lookRange * tuning.lookRange) {
                    looks.remove(self);
                    return;
                }
            }
            yaw = current->yaw;
        } else {
            if (tuning.lookChancePerTenThousand && random->below(10000) < tuning.lookChancePerTenThousand)
                player = level->nearest(position, tuning.lookRange, eligible);
            if (player) {
                looks.put(self, {player->Id(),
                                 now + tuning.minLookTicks +
                                     random->below(tuning.maxLookTicks - tuning.minLookTicks + 1),
                                 yaw});
            } else if (tuning.randomLook && random->below(10000) < 200) {
                yaw += float(random->between(-180, 180));
                looks.put(self, {0, now + 20 + random->below(21), yaw});
            }
        }
        if (player) {
            const double dx = player->X() - position.x, dz = player->Z() - position.z;
            const double dy = player->Y() - position.y - bodyOf(self, self).height * 0.85;
            yaw = float(std::atan2(-dx, dz) * 180.0 / std::numbers::pi);
            pitch = float(-std::atan2(dy, std::hypot(dx, dz)) * 180.0 / std::numbers::pi);
        }
        const float turn = std::remainder(yaw - rotation.headYaw, 360.0f);
        rotation.headYaw += std::clamp(turn, -10.0f, 10.0f);
        rotation.pitch += std::clamp(pitch - rotation.pitch, -40.0f, 40.0f);
        const float offset = std::remainder(rotation.headYaw - rotation.yaw, 360.0f);
        rotation.yaw += offset - std::clamp(offset, -75.0f, 75.0f);
    }

    inline void losePatience(Self<ReadWrite<Patience>, Thinking> self, Change<Patience> patience) {
        const auto [rest] = *self;
        if (--rest.ticks <= 0) {
            patience.remove(self);
        }
    }
}
