#include "client/systems/renderer/gpu/pack/PackGeometryProbe.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>
#include <functional>

namespace {
    using namespace perlin::gpu;
    constexpr uint32_t kSize = PackGeometryProbe::kSize;

    const glm::mat4 projection = glm::perspective(glm::radians(70.0f), 16.0f / 9.0f, 0.05f, 1024.0f);
    const glm::mat4 view = glm::rotate(glm::mat4(1.0f), 0.7f, glm::vec3(0.3f, 1.0f, 0.1f));

    // Draws the quads of the probe into a depth picture, 0 at the camera, the first row at the bottom.
    std::vector<float> Draw(bool flipped, const std::function<void(glm::vec3&, glm::vec4&)>& pack) {
        std::vector<float> depth(size_t{kSize} * kSize, 1.0f);
        const auto corners = PackGeometryProbe::Corners(projection, view);
        for (size_t i = 0; i < corners.size(); i += 6) {
            glm::vec2 lo(1e9f), hi(-1e9f);
            float z = 0;
            for (size_t k = 0; k < 6; ++k) {
                glm::vec3 world = corners[i + k];
                glm::vec4 clip(0.0f);
                pack(world, clip);
                if (clip.w == 0.0f)
                    clip = projection * view * glm::vec4(world, 1.0f);
                const glm::vec3 at = glm::vec3(clip) / clip.w;
                const float row = flipped ? 0.5f + at.y * 0.5f : 0.5f - at.y * 0.5f;
                const glm::vec2 pixel = glm::vec2(at.x * 0.5f + 0.5f, row) * float(kSize);
                lo = glm::min(lo, pixel);
                hi = glm::max(hi, pixel);
                z = at.z * 0.5f + 0.5f;
            }
            for (uint32_t y = 0; y < kSize; ++y)
                for (uint32_t x = 0; x < kSize; ++x)
                    if (x + 0.5f > lo.x && x + 0.5f < hi.x && y + 0.5f > lo.y && y + 0.5f < hi.y)
                        depth[size_t{y} * kSize + x] = z;
        }
        return depth;
    }
    const auto plain = [](glm::vec3&, glm::vec4&) {};
}

TEST(PackGeometryProbe, AcceptsBothOrientations) {
    EXPECT_EQ(PackGeometryProbe::Judge(Draw(true, plain), projection), PackGeometry::Flipped);
    EXPECT_EQ(PackGeometryProbe::Judge(Draw(false, plain), projection), PackGeometry::Upright);
}

TEST(PackGeometryProbe, RefusesMovedVertices) {
    const auto curved = Draw(true, [](glm::vec3& world, glm::vec4&) {
        world.y -= (world.x * world.x + world.z * world.z) / 1000.0f;
    });
    EXPECT_EQ(PackGeometryProbe::Judge(curved, projection), PackGeometry::Custom);
    const auto scaled = Draw(true, [](glm::vec3& world, glm::vec4& clip) {
        clip = projection * view * glm::vec4(world, 1.0f);
        clip.x = clip.x * 0.7f - clip.w * 0.3f;
        clip.y = clip.y * 0.7f - clip.w * 0.3f;
    });
    EXPECT_EQ(PackGeometryProbe::Judge(scaled, projection), PackGeometry::Custom);
}

TEST(PackGeometryProbe, RefusesNothingDrawn) {
    EXPECT_EQ(PackGeometryProbe::Judge(std::vector<float>(size_t{kSize} * kSize, 1.0f), projection),
              PackGeometry::Custom);
    EXPECT_EQ(PackGeometryProbe::Judge({}, projection), PackGeometry::Custom);
}
