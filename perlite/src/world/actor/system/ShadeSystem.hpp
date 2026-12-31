#pragma once
#include "world/actor/ai/WalkTarget.hpp"
#include "world/actor/system/System.hpp"

namespace perlin::server::actor {
    // A skeleton that the sun set on fire runs for cover.
    inline void seekShade(Self<Read<Position>, Read<Burning>, Has<Creature, FleesSun>,
                               Without<Decided, Target>, Maybe<Goal, Patience>, Shape, Thinking>
                              self,
                          Change<Goal> goals, Change<Patience> patience, Change<Decided> decided,
                          Change<GroundPath> paths, SharedWrite<Random> random, Shared<Level> level) {
        constexpr int kRunTicks = 120;
        const auto [position, burning] = *self;
        if (level->server.config.Beta() || !level->day() ||
            underCover(*level, position.x, position.y, position.z)) {
            return;
        }
        const auto* goal = self.find<Goal>();
        if (!goal || !self.has<Patience>() || !underCover(*level, goal->x, goal->y, goal->z)) {
            WalkQuery query{10, 3};
            query.covered = true;
            const auto shade = ChooseWalkTarget(*level, *random, position, bodyOf(self, self),
                                                self.find<Definition>()->def->id, query);
            if (!shade) {
                return;
            }
            paths.remove(self);
            goals.put(self, *shade);
            patience.put(self, {kRunTicks});
        }
        decided.put(self);
    }
}
