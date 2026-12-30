#pragma once
#include <glm/glm.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace perlin::gpu {

    // Occlusion culling compares section bounds with the depth a pack drew. It
    // only holds when the pack's terrain program puts vertices where the camera
    // matrices do. World curvature and scaled-down rendering break that. The
    // probe draws small quads at known places with the pack's own vertex shader.
    enum class PackGeometry : uint8_t { Unknown, Upright, Flipped, Custom };

    struct PackGeometryProbe {
        static constexpr uint32_t kSize = 256;
        static constexpr float kHalfPixels = 2.5f;
        struct Point {
            float x, y, distance;
        };
        // No point mirrors another one vertically, so the two orientations cannot be confused.
        static constexpr std::array<Point, 8> kPoints = {{{0.0f, -0.12f, 6.0f},
                                                          {-0.72f, 0.60f, 12.0f},
                                                          {0.70f, 0.45f, 100.0f},
                                                          {-0.45f, -0.70f, 40.0f},
                                                          {0.55f, -0.62f, 100.0f},
                                                          {0.20f, 0.75f, 40.0f},
                                                          {-0.80f, -0.10f, 100.0f},
                                                          {0.85f, 0.10f, 12.0f}}};

        static float ClipDepth(const glm::mat4& projection, float distance) {
            const glm::vec4 clip = projection * glm::vec4(0.0f, 0.0f, -distance, 1.0f);
            return clip.z / clip.w;
        }

        // World positions of six corners for each point. The projection maps depth to -1..1.
        static std::vector<glm::vec3> Corners(const glm::mat4& projection, const glm::mat4& view) {
            std::vector<glm::vec3> out;
            const glm::mat4 world = glm::inverse(projection * view);
            constexpr float half = kHalfPixels * 2.0f / static_cast<float>(kSize);
            constexpr float corners[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
            for (const Point& p : kPoints)
                for (const auto& c : corners) {
                    const glm::vec4 at = world * glm::vec4(p.x + c[0] * half, p.y + c[1] * half,
                                                           ClipDepth(projection, p.distance), 1.0f);
                    out.push_back(glm::vec3(at) / at.w);
                }
            return out;
        }

        static PackGeometry Judge(std::span<const float> depth, const glm::mat4& projection) {
            const auto matches = [&](bool flipped) {
                for (const Point& p : kPoints) {
                    const float row = flipped ? 0.5f + p.y * 0.5f : 0.5f - p.y * 0.5f;
                    const auto x = static_cast<uint32_t>((p.x * 0.5f + 0.5f) * static_cast<float>(kSize));
                    const auto y = static_cast<uint32_t>(row * static_cast<float>(kSize));
                    const float want = 0.5f - ClipDepth(projection, p.distance) * 0.5f;
                    const float got = 1.0f - depth[size_t{y} * kSize + x];
                    if (!(std::abs(got - want) <= 0.02f * want))
                        return false;
                }
                return true;
            };
            if (depth.size() < size_t{kSize} * kSize)
                return PackGeometry::Custom;
            return matches(true) ? PackGeometry::Flipped
                   : matches(false) ? PackGeometry::Upright
                                    : PackGeometry::Custom;
        }
    };
}
