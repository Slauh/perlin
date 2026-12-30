#include "plugin/CustomProjectiles.hpp"

#include "network/session/Session.hpp"
#include "plugin/ActorApiPolicy.hpp"
#include "plugin/ProjectileSweep.hpp"
#include "server/blocks/LevelBlocks.hpp"
#include "server/level/ActorWorlds.hpp"
#include "server/player/PlayerList.hpp"
#include "world/actor/access/Body.hpp"
#include "world/actor/component/Components.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

namespace perlin::server {
    using abi::Status;
    using api::Fail;

    namespace {
        constexpr int kTickMs = 50;
        constexpr int kLongestTicks = 12000, kUsualTicks = 1200;
        constexpr int kMostBounces = 1000;
        // How far a projectile stays off a face that it bounced from.
        constexpr double kSkin = 1e-6;

        bool ValidBody(const abi::CustomProjectile& p) {
            return actorapi::Velocity(p.vx, p.vy, p.vz) && std::isfinite(p.gravity) &&
                   std::abs(p.gravity) <= 4 && std::isfinite(p.radius) && p.radius >= 0 &&
                   p.radius <= CustomProjectiles::kWidest && p.bounces >= 0 && p.bounces <= kMostBounces &&
                   actorapi::Name(p.tag) && actorapi::Name(p.trailParticle);
        }
    }

    api::Result<uint64_t> CustomProjectiles::Spawn(const std::string& plugin,
                                                   const abi::CustomProjectile& body) {
        if (!ValidBody(body))
            return Fail(Status::BadArguments);
        int dimension = kOverworld;
        if (body.owner) {
            const Session* player = players.InWorld(body.owner);
            ActorManager* actor = player ? nullptr : actors.Owner(body.owner);
            if (!player && !actor)
                return Fail(Status::NotFound);
            dimension = player ? player->DimensionId() : actor->Dimension();
        }
        const auto range = RangeOf(dimension);
        if (!actorapi::Position(body.x, body.y, body.z, range.minY, range.MaxY()))
            return Fail(Status::BadArguments);
        if (!blocks.Read(
                BlockPos::Containing(dimension, body.x, std::min(body.y, double(range.MaxY())), body.z)))
            return Fail(Status::Unavailable);
        if (flying.size() >= kMost ||
            std::ranges::count(flying, plugin, &Flying::plugin) >= static_cast<std::ptrdiff_t>(kMostOfOne))
            return Fail(Status::Unavailable);
        const int ticks =
            body.lifetimeMs == 0
                ? kUsualTicks
                : static_cast<int>(std::min<uint32_t>((body.lifetimeMs - 1) / kTickMs + 1, kLongestTicks));
        flying.push_back({nextId, plugin, dimension, body, ticks});
        return nextId++;
    }

    bool CustomProjectiles::Remove(const std::string& plugin, uint64_t id) {
        return std::erase_if(flying, [&](const Flying& p) {
                   return p.id == id && p.plugin == plugin;
               }) > 0;
    }

    void CustomProjectiles::Drop(const std::string& plugin) {
        std::erase_if(flying, [&](const Flying& p) {
            return p.plugin == plugin;
        });
    }

    void CustomProjectiles::Trail(const Flying& p) const {
        if (p.body.trailParticle.empty())
            return;
        const auto at = BlockPos::Containing(p.dimension, p.body.x, p.body.y, p.body.z);
        for (Session* player : players.In(p.dimension))
            if (player->HasSent(at.Chunk()))
                player->SpawnParticle(p.body.trailParticle, p.body.x, p.body.y, p.body.z);
    }

    bool CustomProjectiles::Move(Flying& p, std::vector<abi::EventProjectileHit>& hits) {
        auto& body = p.body;
        const double radius = std::max(static_cast<double>(body.radius), kSkin);
        const double fastest = std::max({std::abs(body.vx), std::abs(body.vy), std::abs(body.vz)});
        // Steps of less than a block, so that only the blocks next to it matter.
        const int steps = std::max(1, static_cast<int>(std::ceil(fastest)));
        const auto range = RangeOf(p.dimension);

        // The bodies that it could reach in this tick.
        struct Target {
            uint64_t id;
            sweep::Vec low, high;
        };
        std::vector<Target> targets;
        const auto consider = [&](uint64_t id, double x, double y, double z, double width, double height) {
            const double reach = fastest + radius + 4 + std::max(width, height);
            if (id == body.owner || std::abs(x - body.x) > reach || std::abs(y - body.y) > reach ||
                std::abs(z - body.z) > reach)
                return;
            const double half = width / 2 + radius;
            targets.push_back(
                {id, {x - half, y - radius, z - half}, {x + half, y + height + radius, z + half}});
        };
        for (const Session* player : players.In(p.dimension))
            if (!player->Spectator() && !player->Dead())
                consider(player->Id(), player->X(), player->Y() - Session::kEyeHeight, player->Z(), 0.6, 1.8);
        auto& world = actors.In(p.dimension).World();
        for (const auto [entity, id, at] :
             world
                 .view<const actor::ActorId, const actor::Position, const actor::Creature>(
                     entt::exclude<actor::Dying>)
                 .each()) {
            const auto shape = actor::bodyOf(world, entity);
            consider(id.value, at.x, at.y, at.z, static_cast<double>(shape.width),
                     static_cast<double>(shape.height));
        }

        const auto solid = [&](int x, int y, int z) {
            return BlockSolid(blocks.Read({p.dimension, x, y, z}).value_or(BlockRegistry::kAir));
        };
        // Every bounce takes a step of its own; no more of them in one tick than this.
        int bouncesLeft = 16;
        for (double left = steps; left > 1e-9 && bouncesLeft > 0;) {
            const double part = std::min(1.0, left) / steps;
            const sweep::Vec from{body.x, body.y, body.z};
            const sweep::Vec way{body.vx * part, body.vy * part, body.vz * part};
            if (!blocks.Read(BlockPos::Containing(
                    p.dimension, from[0] + way[0],
                    std::clamp(from[1] + way[1], double(range.minY), double(range.MaxY())),
                    from[2] + way[2])))
                return false;
            const auto here = BlockPos::Containing(p.dimension, from[0], from[1], from[2]);
            const bool stuck = solid(here.x, here.y, here.z);
            const auto block =
                stuck ? std::optional<sweep::BlockHit>({sweep::StartsInside(way), here.x, here.y, here.z})
                      : sweep::EnterBlock(from, way, radius, solid);
            std::optional<sweep::Entry> met;
            const Target* target = nullptr;
            for (const Target& t : targets)
                if (const auto entry = sweep::Inside(from, t.low, t.high)
                                           ? std::optional(sweep::StartsInside(way))
                                           : sweep::Enter(from, way, t.low, t.high);
                    entry && (!met || entry->t < met->t)) {
                    met = entry;
                    target = &t;
                }
            const bool bodyFirst = met && (!block || met->t <= block->entry.t);
            const double t = bodyFirst ? met->t : block ? block->entry.t : 1.0;
            body.x += way[0] * t;
            body.y += way[1] * t;
            body.z += way[2] * t;
            left -= std::min(1.0, left) * t;
            if (!bodyFirst && !block)
                continue;
            abi::EventProjectileHit hit;
            hit.id = p.id;
            hit.tag = body.tag;
            hit.kind = bodyFirst ? abi::AimKind::Entity : abi::AimKind::Block;
            hit.x = body.x;
            hit.y = body.y;
            hit.z = body.z;
            hit.entity = bodyFirst ? target->id : 0;
            const auto cell = BlockPos::Containing(p.dimension, body.x, body.y, body.z);
            hit.blockX = bodyFirst ? cell.x : block->x;
            hit.blockY = bodyFirst ? cell.y : block->y;
            hit.blockZ = bodyFirst ? cell.z : block->z;
            const sweep::Entry& entry = bodyFirst ? *met : block->entry;
            hit.face = static_cast<abi::Face>(entry.face);
            hits.push_back(std::move(hit));
            if (bodyFirst || stuck || body.bounces == 0)
                return false;
            --body.bounces;
            --bouncesLeft;
            double* const speed[] = {&body.vx, &body.vy, &body.vz};
            double* const place[] = {&body.x, &body.y, &body.z};
            *speed[entry.axis] = -*speed[entry.axis];
            *place[entry.axis] += std::copysign(kSkin, *speed[entry.axis]);
        }
        body.vy = std::clamp(body.vy - static_cast<double>(body.gravity), -16.0, 16.0);
        return --p.ticks > 0 && body.y > range.minY - 64;
    }

    void CustomProjectiles::Tick(const Hit& report) {
        std::vector<abi::EventProjectileHit> hits;
        std::erase_if(flying, [&](Flying& p) {
            const bool stays = Move(p, hits);
            Trail(p);
            return !stays;
        });
        // The plugins hear of it last: they may spawn and remove projectiles.
        for (const auto& hit : hits)
            report(hit);
    }
}
