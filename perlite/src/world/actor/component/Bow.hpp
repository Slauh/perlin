#pragma once
#include "world/actor/mob/VanillaEntities.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace perlin::server::actor {
    struct Bow {
        VanillaRangedAttack normal, hard;
        int cooldown = 0;
        int remaining = 0, betweenShots = 0, visibleTicks = 0;
        uint64_t tracked = 0;
        int lastTick = -1;
        uint16_t arrowMeta = 0;
        bool snowball = false, trident = false, potion = false;

        void Observe(uint64_t player, int tick, bool visible) {
            if (tracked != player || tick - 1 != lastTick)
                visibleTicks = 0;
            tracked = player;
            lastTick = tick;
            visibleTicks = visible ? std::min(visibleTicks + 1, 72000) : 0;
        }

        bool Hold(const VanillaRangedAttack& attack, double distance, double range) const {
            if (distance > range || visibleTicks < attack.sightTicks)
                return false;
            return !attack.follow || distance <= (attack.minimum > 0 ? attack.minimum + 0.5 : 0);
        }

        bool Fire(const VanillaRangedAttack& attack, double distance, double range, bool visible) {
            const auto interval = [&] {
                if (attack.maxTicks <= 0)
                    return 60;
                const float fraction = static_cast<float>(distance / range);
                return std::max(
                    1, static_cast<int>(std::min(1.e9f, attack.minTicks +
                                                            (attack.maxTicks - attack.minTicks) * fraction)));
            };
            if (remaining == 0) {
                if (cooldown <= 0)
                    cooldown = interval();
                else if (--cooldown == 0)
                    remaining = attack.shots;
                return false;
            }
            if (betweenShots > 0 && --betweenShots > 0)
                return false;
            if (!visible || distance > range || distance < attack.minimum)
                return false;
            cooldown = interval();
            if (--remaining > 0)
                betweenShots = attack.burstTicks;
            return true;
        }
    };
}
