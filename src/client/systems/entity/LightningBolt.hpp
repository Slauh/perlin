#pragma once
#include "client/systems/gfx/RenderContext.hpp"

#include <array>
#include <cstdint>
#include <random>
#include <vector>

#include <glm/glm.hpp>

namespace perlin::entity {
    // A trunk of 128 blocks with two short branches, each made of four square tubes around one another.
    // They have a width in blocks, so bolts far away are thin.
    inline void AppendLightningBolt(std::vector<UiVertex>& out, const glm::vec3& ground, uint32_t seed) {
        constexpr int parts = 8;
        constexpr float partHeight = 16.0f;
        // Added up to light. Front and back of a tube both draw, each with half of the strength.
        constexpr uint32_t colour = 0x26807373u;

        const auto step = [](std::minstd_rand& random, int reach) {
            return static_cast<float>(static_cast<int>(random() % static_cast<uint32_t>(2 * reach + 1)) -
                                      reach);
        };
        std::array<glm::vec2, parts> bend{};
        glm::vec2 foot(0.0f);
        std::minstd_rand shape(seed);
        for (int i = parts - 1; i >= 0; --i) {
            bend[static_cast<size_t>(i)] = foot;
            foot.x += step(shape, 5);
            foot.y += step(shape, 5);
        }
        for (int layer = 0; layer < 4; ++layer) {
            std::minstd_rand random(seed);
            const float width = 0.1f + static_cast<float>(layer) * 0.2f;
            for (int branch = 0; branch < 3; ++branch) {
                const int top = parts - 1 - branch, bottom = branch ? top - 2 : 0;
                glm::vec2 low = bend[static_cast<size_t>(top)] - foot;
                for (int part = top; part >= bottom; --part) {
                    const glm::vec2 high = low;
                    low.x += step(random, branch ? 15 : 5);
                    low.y += step(random, branch ? 15 : 5);
                    const float lowWidth = branch ? width : width * (static_cast<float>(part) * 0.1f + 1.0f);
                    const float highWidth =
                        branch ? width : width * (static_cast<float>(part - 1) * 0.1f + 1.0f);
                    const auto corner = [&](bool upper, float x, float z) {
                        const glm::vec2 at = upper ? high : low;
                        const float w = upper ? highWidth : lowWidth;
                        const float y = static_cast<float>(part + upper) * partHeight;
                        out.push_back({ground.x + at.x + x * w, ground.y + y, ground.z + at.y + z * w, colour,
                                       0.0f, 0.0f});
                    };
                    constexpr float around[5][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}, {-1, -1}};
                    for (int side = 0; side < 4; ++side) {
                        corner(false, around[side][0], around[side][1]);
                        corner(true, around[side][0], around[side][1]);
                        corner(true, around[side + 1][0], around[side + 1][1]);
                        corner(false, around[side + 1][0], around[side + 1][1]);
                    }
                }
            }
        }
    }
}
