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
        constexpr int kUsualCooldown = 60;
        const auto [bow, target, position, age, id] = *self;
        const Session& player = *level->player(target.player);
        const auto& attack = level->difficulty() == 3 && bow.hard.minTicks > 0 ? bow.hard : bow.normal;
        const bool beta = level->server.config.Beta();
        const double range = beta ? 10.0 : attack.radius > 0 ? attack.radius : kUsualRange;
        const double height = bodyOf(self, self).height;
        const double x = player.X() - position.x, z = player.Z() - position.z;
        const double distance = std::sqrt(x * x + z * z);
        const double dy = player.Y() - kEyeHeight - position.y;
        const bool outOfRange = beta ? x * x + dy * dy + z * z >= range * range : distance > range;
        if (beta || age.ticks % 2 == 0) {
            bow.seesTarget =
                level->sees(position, bodyOf(self, self).height, player.X(), player.Y(), player.Z());
        }
        if (outOfRange || !bow.seesTarget) {
            goals.put(self, {player.X(), player.Y(), player.Z()});
        } else {
            goals.remove(self);
        }
        if (bow.cooldown > 0) {
            --bow.cooldown;
            return;
        }
        if (outOfRange || !bow.seesTarget) {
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
        const double speed = beta ? 0.6 : kSpeed;
        spawner.projectile(ProjectileType::Arrow, position.x, eye, position.z, vx / scale * speed,
                           vy / scale * speed, vz / scale * speed, id.value, false);
        level->sound("Bow", position.x, eye, position.z);
        bow.cooldown = beta ? 30
                            : attack.minTicks > 0 ? random->pick(attack.minTicks, attack.maxTicks)
                                                  : kUsualCooldown;
    }
}
