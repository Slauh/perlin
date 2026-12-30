#include "client/systems/player/system/bedrock/travel/FootingSystem.hpp"

#include <cmath>

namespace perlin::movement {
    void feelGround(Query<Read<physics::State>, Has<Travelling>, Maybe<MovementScale>> actors,
                    Shared<Terrain> terrain, Change<Footing> footing) {
        for (const auto [actor, state] : actors.each()) {
            if (!state.onGround) {
                footing.put(actor);
                continue;
            }
            const auto under =
                terrain->blocks->Query(static_cast<int>(std::floor(state.x)),
                                       static_cast<int>(std::floor(static_cast<float>(state.y) + -0.1f)),
                                       static_cast<int>(std::floor(state.z)));
            const bool slippery = under.Empty() && !under.fluid && under.friction <= 0;
            float friction = slippery ? 0.6f : under.friction;
            if (const auto* scale = actors.find<MovementScale>(actor);
                scale && scale->slipperiness && friction == 0.6f)
                friction = *scale->slipperiness;
            footing.put(actor, {.friction = friction, .soulSand = under.surface == 4});
        }
    }
}
