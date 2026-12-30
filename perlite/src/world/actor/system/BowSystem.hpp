#pragma once
#include "world/actor/system/System.hpp"

#include <algorithm>
#include <cmath>

namespace perlin::server::actor {
    // Walks closer while the player is too far away or out of sight, and shoots from there.
    inline void shootAtTarget(Self<ReadWrite<Bow>, Read<Target>, Read<Position>, Read<Age>, Read<ActorId>,
                                   Without<Decided>, Shape, Thinking>
                                  self,
                              Change<Goal> goals, Shared<Level> level, SharedWrite<Random> random,
                              Spawner spawner) {
        constexpr double kUsualRange = 15.0, kSpeed = 1.6;
        const auto [bow, target, position, age, id] = *self;
        const Session& player = *level->player(target.player);
        const auto& attack = level->difficulty() == 3 && bow.hard.minTicks > 0 ? bow.hard : bow.normal;
        const bool beta = level->server.config.Beta();
        const double range = beta ? 10.0 : attack.radius > 0 ? attack.radius : kUsualRange;
        const double height = bodyOf(self, self).height;
        const double x = player.X() - position.x, z = player.Z() - position.z;
        const double distance = std::sqrt(x * x + z * z);
        const double dy = player.Y() - kEyeHeight - position.y;
        const double separation = std::sqrt(x * x + dy * dy + z * z);
        const bool visible = level->sees(position, height, player.X(), player.Y(), player.Z());
        if (beta) {
            const bool chase = separation >= range || !visible;
            if (chase)
                goals.put(self, {player.X(), player.Y(), player.Z()});
            else
                goals.remove(self);
            if (bow.cooldown > 0) {
                --bow.cooldown;
                return;
            }
            if (chase)
                return;
            bow.cooldown = 30;
        } else {
            bow.Observe(target.player, age.ticks, visible);
            if (separation < attack.minimum) {
                const double step = (attack.minimum - separation + 0.5) / std::max(0.001, distance);
                goals.put(self, {position.x - z * step, position.y, position.z - x * step});
            } else if (bow.Hold(attack, separation, range))
                goals.remove(self);
            else
                goals.put(self, {player.X(), player.Y(), player.Z()});
            if (!bow.Fire(attack, separation, range, visible))
                return;
        }
        const double eye = position.y + height * 0.85, y = (player.Y() - 0.6) - eye;
        const double length = std::max(0.01, std::sqrt(x * x + y * y + z * z));
        // The aim is off by (16 - 4 x difficulty) x 0.0075, as vanilla's mob_arrow.
        const double spread = 0.0075 * (beta ? 12 : std::max(0, 16 - 4 * level->difficulty()));
        std::normal_distribution<double> gauss(0.0, 1.0);
        const double vx = x / length + gauss(random->engine) * spread;
        const double vy = (y + distance * 0.2) / length + gauss(random->engine) * spread;
        const double vz = z / length + gauss(random->engine) * spread;
        const double scale = beta ? 1.0 : std::max(1e-6, std::sqrt(vx * vx + vy * vy + vz * vz));
        double speed = beta ? 0.6 : kSpeed;
        auto type = ProjectileType::Arrow;
        ItemStack ammo{};
        if (!beta) {
            if (bow.snowball)
                type = ProjectileType::Snowball;
            else if (bow.trident)
                type = ProjectileType::Trident;
            else if (bow.potion) {
                type = ProjectileType::SplashPotion;
                speed = 0.75;
                if (separation >= 8 && !player.EffectLevel(2))
                    ammo.meta = 17;
                else if (player.Health() >= 8 && !player.EffectLevel(19))
                    ammo.meta = 25;
                else if (separation <= 3 && !player.EffectLevel(18) && random->below(4) == 0)
                    ammo.meta = 34;
                else
                    ammo.meta = 23;
            } else
                ammo.meta = bow.arrowMeta;
        }
        spawner.projectile(type, position.x, eye, position.z, vx / scale * speed, vy / scale * speed,
                           vz / scale * speed, id.value, false, ammo.meta ? &ammo : nullptr);
        level->sound(!beta && bow.potion    ? "Throw"
                     : !beta && bow.trident ? "ItemTridentThrow"
                                            : "Bow",
                     position.x, eye, position.z);
    }
}
