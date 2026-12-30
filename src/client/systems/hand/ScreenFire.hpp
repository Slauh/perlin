#pragma once
#include "render/UiPrimitives.hpp"

#include <glm/glm.hpp>

#include <vector>

namespace perlin::hand {
    // The flames before the eyes of a burning player, in quads of four vertices.
    struct ScreenFire {
        std::vector<UiVertex> vertices;
        glm::mat4 model{1.0f};
        float alphaCutoff = 0.0f;
    };

    // `view` is the camera's view around the eye. Yaw and pitch are the player's, in degrees.
    ScreenFire bedrockScreenFire(const glm::mat4& view, float yaw, float pitch);
    ScreenFire javaScreenFire();
    // A height of 1 is the usual one and 0 puts the flames below the picture. Negative values change nothing.
    void styleScreenFire(ScreenFire& fire, float height, float opacity);
}
