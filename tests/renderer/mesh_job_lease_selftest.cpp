#include "client/systems/renderer/chunk/MeshJobLease.hpp"
#include <gtest/gtest.h>
#include <functional>
#include <thread>
#include <utility>

TEST(MeshJobLease, LivesAsLongAsItsJob) {
    auto count = std::make_shared<perlin::MeshJobCounter>();
    EXPECT_EQ(count->Pending(), 0);
    std::function<void()> queued = [lease = perlin::MeshJobLease(count)] {};
    EXPECT_EQ(count->Pending(), 1);
    {
        auto copy = queued;
        auto worker = std::exchange(queued, {});
        EXPECT_EQ(count->Pending(), 2);
        worker();
        worker = {};
        EXPECT_EQ(count->Pending(), 1);
    }
    EXPECT_EQ(count->Pending(), 0);
}

TEST(MeshJobLease, WaitObservesWorkerWritesAfterLastRelease) {
    auto count = std::make_shared<perlin::MeshJobCounter>();
    int result = 0;
    std::thread worker([lease = perlin::MeshJobLease(count), &result]() mutable {
        const auto active = std::move(lease);
        result = 42;
    });
    count->Wait();
    EXPECT_EQ(result, 42);
    EXPECT_EQ(count->Pending(), 0);
    worker.join();
}
