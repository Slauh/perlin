#include "client/features/mods/ModActorsState.hpp"
#include "client/features/mods/ModTiming.hpp"
#include "client/features/mods/ModMovementRules.hpp"
#include "client/systems/actor/ProjectileMotion.hpp"
#include "client/systems/blocks/BlockCollision.hpp"
#include "client/systems/player/Interaction.hpp"
#include "client/systems/player/component/bedrock/Orders.hpp"
#include "client/systems/renderer/LevelRenderer.hpp"
#include "world/level/block/Blocks.hpp"

#include <algorithm>
#include <cmath>

namespace perlin {
    namespace {
        using abi::Op;
        using abi::Status;
        using mods::CallContext;
        namespace flight = entity::motion;

        constexpr uint32_t kMostSteps = 100;
        constexpr size_t kLongestFlight = 200;

        bool OnJava(const GameSession& live) {
            return live.gameEdition() == SessionEdition::Java;
        }

        abi::PredictedStep StepOf(uint64_t tick, const physics::State& state) {
            return {tick, state.x, state.y, state.z, state.vx, state.vy, state.vz, state.onGround};
        }
    }

    movement::MoveTune ModHost::ModActorsState::TuneOfMoves() const {
        movement::MoveTune tune;
        for (size_t i = 0; i < movement::kMoveRules; ++i)
            if (const auto found = moves.FindEntry(i))
                tune.values[i] = found->value;
        return tune;
    }

    void ModHost::ModActorsState::ShowMoves(LocalPlayer& player) {
        if (movesShown == moves.Serial())
            return;
        movesShown = moves.Serial();
        player.SetMoveTune(TuneOfMoves());
    }

    void ModHost::ModActorsState::RegisterMovement(ModHost& host) {
        auto& scope = host.scope;
        const auto currentTune = [this] {
            const std::lock_guard lock(mutex);
            return TuneOfMoves();
        };

        scope.Register(
            Op::MovementRulesGet, [&host, currentTune](CallContext&, abi::Reader& r, abi::Writer& w) {
                if (r.Remaining())
                    return Status::BadArguments;
                if (!host.modLive)
                    return Status::Unavailable;
                const bool java = OnJava(*host.modLive);
                const auto& player = host.deps.player;
                w.write(mods::ToRules(
                    java ? player.GameMoves() : movement::tuned(player.GameMoves(), currentTune()), java));
                return Status::Ok;
            });

        scope.Register(Op::MovementRulesSet, [this, &host](CallContext& ctx, abi::Reader& r, abi::Writer&) {
            const auto in = r.read<abi::MovementRulesSetRequest>();
            const auto until = mods::LeaseEnd(mods::OverrideNow(), in.ticks);
            if (!r.Ok() || r.Remaining() || !until || !mods::GoodRules(in.rules))
                return Status::BadArguments;
            if (!host.modLive)
                return Status::Unavailable;
            const auto tune = mods::TuneFor(in.rules, host.deps.player.GameMoves(), OnJava(*host.modLive));
            if (!tune)
                return Status::Unavailable;
            std::lock_guard lock(mutex);
            moves.Drop(ctx.plugin);
            for (size_t i = 0; i < movement::kMoveRules; ++i)
                if (tune->values[i])
                    moves.Set(ctx.plugin, i, *tune->values[i], *until);
            return Status::Ok;
        });

        scope.Register(Op::MovementPredict, [&host, currentTune](CallContext&, abi::Reader& r,
                                                                 abi::Writer& w) {
            const auto in = r.read<abi::MovementPredictRequest>();
            const auto& keys = in.input;
            if (!r.Ok() || r.Remaining() || in.steps > kMostSteps ||
                !mods::Finite(keys.forward, keys.strafe, in.yaw))
                return Status::BadArguments;
            auto& player = host.deps.player;
            const auto actor = player.Actor();
            if (!host.modLive || OnJava(*host.modLive) || player.Riding() ||
                !actor.all_of<movement::Simulated, physics::Attributes, physics::MoveVector>())
                return Status::Unavailable;
            const auto& live = *host.modLive;
            std::optional<movement::MoveKeys> pressed;
            if (keys.active)
                pressed = {std::clamp(keys.forward, -1.0f, 1.0f), std::clamp(keys.strafe, -1.0f, 1.0f),
                           keys.jump, keys.sneak, keys.sprint};
            const auto& level = host.deps.levelRenderer;
            const LevelCollision world(live.NetLevel(), level ? &level->Blocks() : nullptr);
            const auto path = movement::foresee(*actor.registry(), actor.entity(), world, pressed, in.yaw,
                                                in.steps, movement::tuned(player.GameMoves(), currentTune()));
            abi::MovementPredictResponse out;
            uint64_t tick = live.Movement().LastAuthTick();
            for (const auto& state : path)
                out.path.push_back(StepOf(++tick, state));
            w.write(out);
            return Status::Ok;
        });

        scope.Register(Op::TrajectoryPredict, [&host](CallContext&, abi::Reader& r, abi::Writer& w) {
            const auto in = r.read<abi::TrajectoryPredictRequest>();
            if (!r.Ok() || r.Remaining() || in.item.empty() || in.item.size() > 256 ||
                !mods::Finite(in.charge) || in.charge < 0)
                return Status::BadArguments;
            if (!host.modLive || !host.deps.levelRenderer)
                return Status::Unavailable;
            const auto& live = *host.modLive;
            const bool java = OnJava(live);
            abi::TrajectoryPredictResponse out;
            if (in.item != "bow" && in.item != "minecraft:bow" && !mods::LaunchOf(in.item, 1.0f, java))
                return Status::NotFound;
            const auto launch = mods::LaunchOf(in.item, std::min(in.charge, 1.0f), java);
            const auto profile =
                launch ? flight::Profile(launch->type, java, live.World().betaWorld) : std::nullopt;
            if (!launch || !profile) {
                w.write(out);
                return Status::Ok;
            }

            const auto& camera = host.deps.camera;
            const auto direction = [&](float pitch) {
                return glm::dvec3(mods::Facing(camera.yaw - 90.0f, pitch)[2]);
            };
            // The angle of a bottle turns only the way up, as the game does it.
            const float pitch = -camera.pitch;
            glm::dvec3 way = direction(pitch);
            if (launch->pitchOffset != 0)
                way.y = direction(pitch + launch->pitchOffset).y;
            glm::dvec3 velocity = glm::normalize(way) * static_cast<double>(launch->power);
            const auto& self = host.deps.player.State();
            const glm::dvec3 hand(self.x, self.y + host.deps.player.EyeHeight(live) - launch->drop, self.z);
            glm::dvec3 at = hand;

            const auto& blocks = host.deps.levelRenderer->Blocks();
            const LevelCollision world(live.NetLevel(), &blocks);
            flight::Terrain terrain;
            terrain.query = [&world](int x, int y, int z) {
                return world.Query(x, y, z);
            };
            const auto entities = live.Entities().Snapshot();
            const uint64_t selfId = live.Movement().RuntimeId();
            const auto start = live.Movement().LastAuthTick();
            for (size_t i = 0; i < kLongestFlight; ++i) {
                const double length = glm::length(velocity);
                const auto cell = glm::ivec3(glm::floor(at));
                if (length < 1e-6 || !world.CollisionChunkReady(cell.x >> 4, cell.z >> 4))
                    break;
                const AimHit hit = Raycast(
                    live.NetLevel(), &blocks, entities,
                    [&host](const entity::Entity& actor) {
                        const auto [width, height] = host.deps.entityRenderer.HitBox(actor);
                        return glm::vec2(width, height);
                    },
                    at, velocity / length, length, length, FluidAim::None, live.Rules().pick, 1.0, {},
                    [selfId](const entity::Entity& actor) {
                        return actor.runtimeId == selfId;
                    });
                if (hit.kind != AimHit::Kind::None) {
                    out.hit.hit = true;
                    out.hit.kind = static_cast<abi::AimKind>(hit.kind);
                    out.hit.x = hit.point.x;
                    out.hit.y = hit.point.y;
                    out.hit.z = hit.point.z;
                    out.hit.distance = static_cast<float>(glm::distance(hit.point, hand));
                    if (hit.kind == AimHit::Kind::Block) {
                        out.hit.blockX = hit.bx;
                        out.hit.blockY = hit.by;
                        out.hit.blockZ = hit.bz;
                        out.hit.face = static_cast<abi::Face>(hit.face);
                        bool loaded = false;
                        out.hit.blockName = BlockRegistry::Instance().Name(
                            live.NetLevel().GetBlock(hit.bx, hit.by, hit.bz, loaded));
                    } else {
                        out.hit.entity = hit.entity;
                    }
                    out.points.push_back({start + i + 1, hit.point.x, hit.point.y, hit.point.z, velocity.x,
                                          velocity.y, velocity.z, false});
                    break;
                }
                const bool water = terrain.InWater(at, profile->width * 0.5, profile->height);
                at += velocity;
                velocity = flight::AdvanceVelocity(velocity, *profile, water, java);
                out.points.push_back(
                    {start + i + 1, at.x, at.y, at.z, velocity.x, velocity.y, velocity.z, false});
            }
            w.write(out);
            return Status::Ok;
        });
    }
}
