#pragma once
#include "client/systems/player/component/bedrock/interaction/CrossbowCharged.hpp"
#include "client/systems/player/component/bedrock/interaction/RepeatingUse.hpp"
#include "util/Ecs.hpp"

namespace perlin::interaction {
    using namespace ecs;

    void holdBackChargedCrossbow(Query<Has<CrossbowCharged>> loaded, Change<CrossbowCharged> charged,
                                 Change<RepeatingUse> repeating);
}
