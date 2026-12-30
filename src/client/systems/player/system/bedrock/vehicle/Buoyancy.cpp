#include "client/systems/player/system/bedrock/vehicle/Buoyancy.hpp"

#include "world/movement/PlayerPhysics.hpp"

#include <algorithm>
#include <cmath>

namespace perlin::movement::vehicle {
    namespace {
        bool carries(const physics::BlockShape& block, Liquids liquids) {
            return block.fluid == 1 || (liquids == Liquids::WaterAndLava && block.fluid == 2);
        }

        float liquidTop(const physics::BlockShape& block, int y) {
            const float height = block.fluidLevel > 0 ? block.fluidLevel :
                                 block.fluidDepth < 8 ? (8 - block.fluidDepth) / 9.f : 1.f;
            return static_cast<float>(y) + height;
        }
    }

    Immersion immersionAt(const physics::World& world, const Position& position, Liquids liquids) {
        const int x = static_cast<int>(std::floor(position.x));
        const int y = static_cast<int>(std::floor(position.y));
        const int z = static_cast<int>(std::floor(position.z));
        const physics::BlockShape here = world.Query(x, y, z);
        if (!carries(here, liquids)) {
            return Immersion::None;
        }
        if (carries(world.Query(x, y + 1, z), liquids)) {
            return Immersion::Submerged;
        }
        return liquidTop(here, y) > position.y ? Immersion::Surface : Immersion::None;
    }

    float liftAt(Immersion immersion, float y) {
        if (immersion == Immersion::None) {
            return 0.0f;
        }
        if (immersion == Immersion::Submerged) {
            return 1.0f;
        }
        const float fraction = y - static_cast<float>(static_cast<int>(std::floor(y)));
        return std::clamp((1.0f - fraction) * 0.9f + 0.1f, 0.0f, 1.0f);
    }

    float floatingSpeed(float lift, float wave) {
        return ((lift - wave) + -0.1f) * 0.15f;
    }
}
