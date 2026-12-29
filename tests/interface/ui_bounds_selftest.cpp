#include "client/systems/renderer/gpu/passes/UiMeshUpdate.hpp"
#include "client/systems/renderer/gpu/passes/UiBounds.hpp"
#include <gtest/gtest.h>
#include <array>
#include <cstring>
#include <random>

TEST(UiBounds, MatchTheScalarReference) {
    std::array<perlin::UiVertex, 1024> vertices{};
    std::mt19937 random(8437);
    std::uniform_real_distribution<float> coord(-128.0f, 128.0f);
    const auto matches = [&](uint32_t count) {
        float expected[4], actual[4];
        perlin::gpu::ScalarSphere(vertices.data(), count, expected);
        perlin::gpu::UiSphere(vertices.data(), count, actual);
        return std::memcmp(expected, actual, sizeof(actual)) == 0;
    };
    EXPECT_TRUE(matches(0));
    EXPECT_TRUE(matches(16));
    for (uint32_t n = 1; n <= vertices.size(); ++n) {
        vertices[n - 1] = {coord(random), coord(random), coord(random), 0, 0, 0};
        ASSERT_TRUE(matches(n));
    }
    for (auto& vertex : vertices)
        vertex.z = -0.0f;
    EXPECT_TRUE(matches(1024));
}

TEST(UiBounds, FadesReuseStorageWithoutMutatingQueuedPackGeometry) {
    using namespace perlin;
    auto mesh = std::make_shared<std::vector<UiVertex>>(8);
    auto next = *mesh;
    next[3].abgr = 0xFFFFFFFF;
    EXPECT_FALSE(gpu::UiPositionsChanged(mesh->data(), next.data(), 3, 4));
    const auto* data = mesh->data();
    gpu::UpdateUiMirror(mesh, next.data(), 3, 4);
    EXPECT_EQ(mesh->data(), data);
    std::shared_ptr<const std::vector<UiVertex>> snapshot = mesh;
    next[4].x = 2.f;
    EXPECT_TRUE(gpu::UiPositionsChanged(mesh->data(), next.data(), 4, 5));
    gpu::UpdateUiMirror(mesh, next.data(), 4, 5);
    EXPECT_EQ(snapshot->at(4).x, 0.f);
    EXPECT_EQ(mesh->at(4).x, 2.f);
    EXPECT_EQ(mesh->at(3).abgr, 0xFFFFFFFFu);
}
