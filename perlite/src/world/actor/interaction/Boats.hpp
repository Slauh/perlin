#pragma once
#include "world/actor/access/Level.hpp"
#include "world/actor/access/Roster.hpp"
#include "world/actor/component/Boat.hpp"
#include "world/actor/component/Position.hpp"
#include "world/actor/component/Rotation.hpp"
#include "world/actor/component/ActorId.hpp"
#include "world/level/block/Waterlog.hpp"
#include "world/level/levelgen/bedrock/BlockTraits.hpp"
#include <cmath>

namespace perlin::server::actor {
    inline proto::Link boatLink(uint64_t id, uint64_t rider, bool mount) {
        proto::Link link{};
        link.riddenEntityId = static_cast<int64_t>(id);
        link.riderEntityId = static_cast<int64_t>(rider);
        link.type = mount ? 1 : 0;
        return link;
    }

    inline void setDriver(entt::registry& world, entt::entity entity, uint64_t driver) {
        auto& boat = world.get<Boat>(entity);
        if (driver == boat.driver)
            return;
        proto::SetEntityLinkPacket packet;
        packet.link = boatLink(world.get<ActorId>(entity).value, driver ? driver : boat.driver, driver != 0);
        boat.driver = driver;
        world.ctx().get<Level>().eachPlayer([&](Session* player) { player->Send(packet); });
    }

    inline void tickBoats(entt::registry& world) {
        auto& level = world.ctx().get<Level>();
        for (auto [entity, boat, at] : world.view<Boat, Position>().each()) {
            if (boat.driver) {
                const auto* rider = level.player(boat.driver);
                if (rider && !rider->Dead())
                    continue;
                setDriver(world, entity, 0);
            }
            if (!level.loaded(at.x, at.z))
                continue;
            const auto cell = blockAt(at.x, at.y - 0.1, at.z);
            const auto block = level.block(cell);
            if (waterlog::IsWater(block)) {
                const int depth = bedrock::Blocks::Get().Int(block, "liquid_depth").value_or(0);
                const double surface = cell.y + (depth >= 8 ? 1.0 : (8 - depth) / 9.0);
                at.y += (surface - 0.15 - at.y) * 0.25;
            } else if (!level.solid(at.x, at.y - 0.08, at.z)) {
                at.y -= 0.08;
            }
        }
    }
}
