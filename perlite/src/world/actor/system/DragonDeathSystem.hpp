#pragma once
#include "world/actor/system/System.hpp"
#include "world/level/end/DragonFight.hpp"

#include "world/level/end/EndFightRules.hpp"

#include <cmath>
#include <numbers>

namespace perlin::server::actor {
    // Ten seconds of rising and bursting, the experience in the last two and a half.
    inline void dieAsDragon(Self<ReadWrite<DragonDeath>, ReadWrite<Position>, ReadWrite<Rotation>,
                                 Read<ActorId>, Read<Definition>, ReadWrite<Health>>
                                self,
                            Shared<Level> level, SharedWrite<Random> random, SharedWrite<Outbox> outbox, Spawner spawner, Combat combat,
                            EndTurn endTurn) {
        constexpr int kEndTicks = 200;
        const auto [death, position, rotation, id, definition, health] = *self;
        endTurn();
        auto& fight = level->server.fight;
        if (!death.atPodium && level->dimension == kEnd && fight.Dragon() == id.value) {
            const double dx = -position.x, dy = fight.PortalY() + 4.0 - position.y, dz = -position.z;
            const double distance = std::hypot(dx, dy, dz);
            if (distance >= 10 && distance <= 150 && fight.PortalY() >= 0) {
                const double step = 3.0 / distance;
                position.x += dx * step;
                position.y += dy * step;
                position.z += dz * step;
                rotation.yaw = rotation.headYaw =
                    static_cast<float>(std::atan2(-dx, dz) * 180.0 / std::numbers::pi);
                if (++death.flightTicks % 10 == 0) {
                    const double x = position.x + random->between(-4, 4);
                    const double y = position.y + random->between(0, 4);
                    const double z = position.z + random->between(-4, 4);
                    for (Session* player : level->players())
                        player->SpawnParticle("minecraft:dragon_death_explosion_emitter", x, y, z);
                }
                return;
            }
        }
        death.atPodium = true;
        if (++death.ticks == 1) {
            health.current = 0;
            outbox->events.push_back({id.value, 37});
        }
        position.y += 0.1;
        rotation.yaw += 20.0f;
        rotation.headYaw = rotation.yaw;
        if (death.ticks == 2) {
            for (Session* player : level->players()) {
                player->PlaySoundTo("mob.enderdragon.death", position.x, position.y, position.z, 4.0f, 1.0f);
            }
        }
        if (death.ticks >= 180 && death.ticks <= kEndTicks) {
            for (Session* player : level->players()) {
                const double x = random->below(800) / 100.0 - 4.0, y = random->below(400) / 100.0 - 2.0,
                             z = random->below(800) / 100.0 - 4.0;
                player->SpawnParticle("minecraft:dragon_death_explosion_emitter", position.x + x,
                                      position.y + 2.0 + y, position.z + z);
            }
        }
        const bool repeat = fight.Dragon() == id.value && fight.PreviouslyKilled();
        const int xp = theend::dragonXp(death.ticks, repeat);
        if (xp && level->rule("domobloot"))
            spawner.experience(position.x, position.y, position.z, xp);
        if (death.ticks < kEndTicks)
            return;
        level->server.events.EntityDeath(id.value, definition.def->id, position.x, position.y, position.z,
                                         nullptr);
        combat.vanish(self);
        if (level->dimension == kEnd) {
            fight.DragonKilled(id.value);
        }
    }
}
