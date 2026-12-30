#pragma once
#include "world/actor/spawn/SpawnDistance.hpp"
#include "world/actor/system/System.hpp"

#include <algorithm>
#include <limits>

namespace perlin::server::actor {
    inline void despawnFarFromPlayers(Self<Read<Position>, ReadWrite<Age>, Has<Creature>, Without<Persistent>> self,
                                      Shared<Level> level, SharedWrite<Random> random, Spawner spawner) {
        const auto [position, age] = *self;
        double nearest = std::numeric_limits<double>::max();
        const auto& config = level->server.config;
        const bool bedrock = !config.Beta() && config.generator != "java";
        level->eachPlayer([&](const Session* player) {
            if (bedrock && player->Spectator())
                return;
            const double dx = player->X() - position.x, dy = player->Y() - (bedrock ? kEyeHeight : 0.0) - position.y,
                         dz = player->Z() - position.z;
            nearest = std::min(nearest, dx * dx + dy * dy + dz * dz);
        });
        if (bedrock) {
            if (nearest != std::numeric_limits<double>::max() &&
                spawnDistance::despawn(nearest, config.tickDistance, age.despawnTicks,
                                       [&](int n) { return random->oneIn(n); }))
                spawner.remove(self);
            return;
        }
        if (config.Beta()) {
            if (nearest == std::numeric_limits<double>::max())
                return;
            if (nearest > 128.0 * 128.0) {
                spawner.remove(self);
                return;
            }
            if (age.despawnTicks <= 600)
                ++age.despawnTicks;
            if (age.despawnTicks > 600 && random->oneIn(800)) {
                if (nearest < 32.0 * 32.0)
                    age.despawnTicks = 0;
                else
                    spawner.remove(self);
            }
            return;
        }
        if (nearest > 128.0 * 128.0 || (nearest > 32.0 * 32.0 && random->oneIn(800))) {
            spawner.remove(self);
        }
    }

    inline void leaveInPeaceful(Self<Has<Hostile>, Without<Persistent>> self, Shared<Level> level,
                                Combat combat, EndTurn endTurn) {
        if (level->difficulty() == 0) {
            if (level->server.config.Beta())
                combat.vanish(self);
            else
                combat.die(self, nullptr);
            endTurn();
        }
    }
}
