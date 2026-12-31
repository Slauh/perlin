#pragma once
#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <vector>

namespace perlin::nbt {
    struct Value;
}

namespace perlin::particle {
    struct FireworkBlast {
        enum class Shape : uint8_t { SmallBall, LargeBall, Star, Creeper, Burst };
        Shape shape = Shape::SmallBall;
        std::vector<glm::vec3> colours, fades;
        bool trail = false, flicker = false;
    };

    struct Firework {
        glm::dvec3 at{0.0}, velocity{0.0}; // blocks for each tick
        std::shared_ptr<const std::vector<FireworkBlast>> blasts;
    };

    // Servers send either the data of the rocket or the whole item around it.
    std::vector<FireworkBlast> ReadFireworkBlasts(const nbt::Value& rocket);
}
