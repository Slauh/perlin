#pragma once
#include "client/systems/player/component/bedrock/interaction/HeldUseEnded.hpp"
#include "client/systems/player/component/bedrock/interaction/RepeatingUse.hpp"
#include "client/systems/player/component/bedrock/interaction/UseInput.hpp"
#include "client/systems/player/component/bedrock/interaction/UseNeedsRelease.hpp"
#include "util/Ecs.hpp"

namespace perlin::interaction {
    using namespace ecs;

    void forgetReleasedUse(Query<Read<UseInput>> users, Change<UseNeedsRelease> needsRelease,
                           Change<RepeatingUse> repeating, Change<HeldUseEnded> ended);
}
