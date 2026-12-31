#pragma once
#include "client/systems/player/component/bedrock/interaction/HeldItem.hpp"

namespace perlin::interaction {
    // The button must come up before it can use this item again.
    struct UseNeedsRelease {
        HeldItem item;
    };
}
