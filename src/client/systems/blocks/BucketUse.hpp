#pragma once
#include <cstdint>
#include <glm/vec3.hpp>
#include <optional>
#include <string_view>

namespace perlin {
    class BlockRegistry;
    class Level;
}

namespace perlin::blockuse {
    struct BucketUse {
        glm::ivec3 cell{0}; // where the content goes to or comes from
        std::string_view turnsInto;
    };

    // Milk is drunk, every other bucket is filled or emptied.
    bool IsBucket(std::string_view item);
    // Whether water can stay around a block. A whole block keeps it out, except for those with holes.
    bool Soaks(const BlockRegistry& registry, uint16_t block);
    std::optional<BucketUse> UseBucket(const BlockRegistry& registry, const Level& level,
                                       std::string_view item, glm::ivec3 clicked, int face);
}
