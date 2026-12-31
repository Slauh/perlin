#pragma once

#include "client/systems/attachable/Geometry.hpp"

#include <vector>

namespace perlin::attachable {
    // An arm of a player model about its shoulder, with Y pointing towards the hand. Empty when it has none.
    struct ModelArm {
        std::vector<Quad> base, sleeve;
    };
    ModelArm ArmOfModel(const Geometry& model, bool right);
}
