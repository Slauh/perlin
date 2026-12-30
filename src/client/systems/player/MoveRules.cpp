#include "client/systems/player/MoveRules.hpp"

#include "client/systems/player/component/bedrock/Body.hpp"
#include "client/systems/player/component/bedrock/HeadInWater.hpp"
#include "client/systems/player/component/bedrock/Orders.hpp"
#include "client/systems/player/component/bedrock/SneakSpeed.hpp"
#include "client/systems/player/component/shared/SetFlag.hpp"
#include "client/systems/player/component/shared/Terrain.hpp"
#include "client/systems/player/system/bedrock/MovementTick.hpp"

namespace perlin::movement {
    MoveValues readMoves(const entt::registry& actors, entt::entity actor) {
        MoveValues out = kUsualMoves;
        const auto& attributes = actors.get<physics::Attributes>(actor);
        const bool sprinting = actors.all_of<Sprinting>(actor);
        const float sprint = kUsualMoves[MoveRule::SprintFactor];
        out[MoveRule::WalkSpeed] = sprinting ? attributes.speed / sprint : attributes.speed;
        out[MoveRule::StepHeight] = attributes.maxAutoStep;
        if (attributes.airSpeed)
            out[MoveRule::AirControl] = *attributes.airSpeed;
        if (const auto* fly = actors.try_get<FlySpeed>(actor))
            out[MoveRule::FlySpeed] = fly->horizontal;
        return out;
    }

    void tuneMoves(entt::registry& actors, entt::entity actor, const MoveValues& game, const MoveTune& tune) {
        const bool sprinting = actors.all_of<Sprinting>(actor);
        const MoveValues moves = tuned(game, tune);
        auto& attributes = actors.get<physics::Attributes>(actor);
        if (tune[MoveRule::WalkSpeed] || (sprinting && tune[MoveRule::SprintFactor]))
            attributes.speed =
                moves[MoveRule::WalkSpeed] * (sprinting ? moves[MoveRule::SprintFactor] : 1.0f);
        if (tune[MoveRule::StepHeight])
            attributes.maxAutoStep = moves[MoveRule::StepHeight];
        if (tune[MoveRule::AirControl])
            attributes.airSpeed =
                moves[MoveRule::AirControl] * (sprinting ? moves[MoveRule::SprintFactor] : 1.0f);
        if (tune[MoveRule::FlySpeed])
            actors.get_or_emplace<FlySpeed>(actor).horizontal = moves[MoveRule::FlySpeed];
        if (tune[MoveRule::Gravity] || tune[MoveRule::JumpVelocity] || tune[MoveRule::Slipperiness]) {
            auto& scale = actors.get_or_emplace<MovementScale>(actor);
            scale.gravity *= moves[MoveRule::Gravity] / kUsualMoves[MoveRule::Gravity];
            scale.jump *= moves[MoveRule::JumpVelocity] / kUsualMoves[MoveRule::JumpVelocity];
            scale.slipperiness = tune[MoveRule::Slipperiness];
        }
    }

    std::vector<physics::State> foresee(const entt::registry& actors, entt::entity actor,
                                        const physics::World& world, const std::optional<MoveKeys>& keys,
                                        float yaw, size_t steps, const MoveValues& moves) {
        Orders orders(actors, actor);
        // These happen once, in the tick that asked for them.
        orders.set<RiptideRequest>(false);
        orders.set<SpinTargets>(false);
        orders.edit<StartingEffects>().effects.clear();
        auto& jump = orders.edit<JumpInput>();
        auto& sneak = orders.edit<SneakInput>();
        jump.update(keys ? keys->jump : jump.held);
        sneak.update(keys ? keys->sneak : sneak.held);
        if (keys) {
            const bool slow = keys->sneak && !orders.has<Flying>() && !orders.has<Swimming>();
            orders.edit<physics::MoveVector>() = physics::ProcessMoveInput(
                keys->forward, keys->strafe, slow, actors.get<physics::State>(actor).inWater, 1.0f,
                moves[MoveRule::SneakFactor]);
            const bool sprints = keys->sprint && keys->forward > 0 && !keys->sneak;
            if (sprints != orders.has<Sprinting>()) {
                const float factor = moves[MoveRule::SprintFactor];
                auto& attributes = orders.edit<physics::Attributes>();
                attributes.speed = sprints ? attributes.speed * factor : attributes.speed / factor;
                if (attributes.airSpeed)
                    *attributes.airSpeed *= sprints ? factor : 1.0f / factor;
                orders.set<Sprinting>(sprints);
            }
        }

        entt::registry copies;
        const entt::entity copy = copies.create();
        Body(actors, actor).restore(copies, copy);
        orders.restore(copies, copy);
        copies.ctx().insert_or_assign(Terrain{&world});
        auto& state = copies.get<physics::State>(copy);
        std::vector<physics::State> path;
        path.reserve(steps);
        for (size_t i = 0; i < steps; ++i) {
            state.yaw = yaw;
            ecs::run(bedrockMovement.immerse, copies);
            ecs::run(bedrockMovement.travel, copies);
            path.push_back(state);
            copies.get<JumpInput>(copy).update(jump.held);
            copies.get<SneakInput>(copy).update(sneak.held);
        }
        return path;
    }
}
