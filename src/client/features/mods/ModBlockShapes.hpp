#pragma once
#include "client/systems/gfx/RenderContext.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <glm/glm.hpp>

// Triangles for the blocks that plugins mark.
namespace perlin::mods {
    inline void AddFlat(std::vector<UiVertex>& out, const std::array<glm::vec3, 4>& corners,
                        uint32_t colour) {
        for (const size_t i : {0, 1, 2, 0, 2, 3})
            out.push_back({corners[i].x, corners[i].y, corners[i].z, colour, 0.0f, 0.0f});
    }

    // Four strips along the edges of each side, so that a corner has no gap from any view.
    inline void AddBoxEdges(std::vector<UiVertex>& out, glm::vec3 lo, glm::vec3 hi, float width,
                            uint32_t colour) {
        for (int axis = 0; axis < 3; ++axis) {
            const int u = (axis + 1) % 3, v = (axis + 2) % 3;
            const float wide = std::min({width, (hi[u] - lo[u]) * 0.5f, (hi[v] - lo[v]) * 0.5f});
            const auto strip = [&](float at, float u0, float u1, float v0, float v1) {
                std::array<glm::vec3, 4> corners;
                const std::array<glm::vec2, 4> flat{glm::vec2{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
                for (size_t i = 0; i < 4; ++i) {
                    corners[i][axis] = at;
                    corners[i][u] = flat[i].x;
                    corners[i][v] = flat[i].y;
                }
                AddFlat(out, corners, colour);
            };
            for (const float at : {lo[axis], hi[axis]}) {
                strip(at, lo[u], hi[u], lo[v], lo[v] + wide);
                strip(at, lo[u], hi[u], hi[v] - wide, hi[v]);
                strip(at, lo[u], lo[u] + wide, lo[v] + wide, hi[v] - wide);
                strip(at, hi[u] - wide, hi[u], lo[v] + wide, hi[v] - wide);
            }
        }
    }

    inline void AddBoxSides(std::vector<UiVertex>& out, glm::vec3 lo, glm::vec3 hi, uint32_t colour) {
        for (int axis = 0; axis < 3; ++axis) {
            const int u = (axis + 1) % 3, v = (axis + 2) % 3;
            for (const float at : {lo[axis], hi[axis]}) {
                std::array<glm::vec3, 4> corners;
                const std::array<glm::vec2, 4> flat{
                    glm::vec2{lo[u], lo[v]}, {hi[u], lo[v]}, {hi[u], hi[v]}, {lo[u], hi[v]}};
                for (size_t i = 0; i < 4; ++i) {
                    corners[i][axis] = at;
                    corners[i][u] = flat[i].x;
                    corners[i][v] = flat[i].y;
                }
                AddFlat(out, corners, colour);
            }
        }
    }

    inline uint32_t FadedColour(uint32_t argb, float amount) {
        const auto alpha = static_cast<uint32_t>(static_cast<float>(argb >> 24) * amount);
        return (argb & 0x00FFFFFFu) | alpha << 24;
    }

    // Less light, the same alpha. The order of the colours does not matter.
    inline uint32_t ShadedColour(uint32_t colour, float light) {
        uint32_t out = colour & 0xFF000000u;
        for (const int shift : {0, 8, 16})
            out |= static_cast<uint32_t>(static_cast<float>((colour >> shift) & 0xFF) * light) << shift;
        return out;
    }

    // The side of a cell that a quad covers in full: 0 to 5 for -x, +x, -y, +y, -z, +z, else -1.
    inline int FullSide(const std::array<glm::vec3, 4>& corners) {
        constexpr float kClose = 1e-3f;
        glm::vec3 lo = corners[0], hi = corners[0];
        for (const auto& corner : corners) {
            lo = glm::min(lo, corner);
            hi = glm::max(hi, corner);
        }
        for (int axis = 0; axis < 3; ++axis) {
            const int u = (axis + 1) % 3, v = (axis + 2) % 3;
            if (hi[axis] - lo[axis] > kClose || lo[u] > kClose || lo[v] > kClose || hi[u] < 1 - kClose ||
                hi[v] < 1 - kClose)
                continue;
            if (std::abs(lo[axis]) < kClose)
                return axis * 2;
            if (std::abs(lo[axis] - 1) < kClose)
                return axis * 2 + 1;
        }
        return -1;
    }
}
