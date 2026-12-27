#include "client/systems/multiplayer/session/PacketCapture.hpp"
#include <gtest/gtest.h>

using perlin::session::PacketCapture;

TEST(PacketCapture, OwnerAndOrder) {
    PacketCapture capture;
    const std::vector<uint32_t> ids{5};
    std::vector<uint8_t> bytes{1, 2};
    ASSERT_TRUE(capture.Configure("one", ids, ids, 200));
    EXPECT_FALSE(capture.Configure("two", ids, {}, 20));
    EXPECT_FALSE(capture.Hold(4, true, bytes));
    ASSERT_TRUE(capture.Hold(5, true, bytes));
    bytes[0] = 9;
    ASSERT_TRUE(capture.Hold(5, false, bytes));
    auto head = capture.Peek("one");
    EXPECT_EQ(head.pending, 2u);
    EXPECT_TRUE(head.packet.outgoing);
    EXPECT_EQ(head.packet.body.at(0), 1);
    EXPECT_EQ(capture.Peek("one").packet.token, head.packet.token);
    EXPECT_EQ(capture.Peek("two").pending, 0u);
    EXPECT_FALSE(capture.Take("two", head.packet.token));
    ASSERT_TRUE(capture.Take("one", head.packet.token));
    EXPECT_FALSE(capture.Take("one", head.packet.token));
    EXPECT_FALSE(capture.Peek("one").packet.outgoing);
    EXPECT_TRUE(capture.Configure("one", {}, {}, 0));
    EXPECT_EQ(capture.Peek("one").pending, 0u);
    EXPECT_FALSE(capture.Hold(5, false, bytes));
}

TEST(PacketCapture, LimitsAndSessionIsolation) {
    PacketCapture capture, other;
    const std::vector<uint32_t> ids{0, 1023};
    EXPECT_FALSE(capture.Configure("p", {}, ids, 201));
    ASSERT_TRUE(capture.Configure("p", {}, ids, 200));
    EXPECT_FALSE(capture.Hold(0, false, {}));
    EXPECT_FALSE(capture.Hold(0, true, std::vector<uint8_t>((1u << 20) + 1)));
    for (int i = 0; i < 2048; ++i)
        ASSERT_TRUE(capture.Hold(1023, true, {}));
    EXPECT_FALSE(capture.Hold(0, true, {}));
    auto head = capture.Peek("p");
    EXPECT_EQ(head.overflow, 2u);
    ASSERT_TRUE(other.Configure("p", {}, ids, 200));
    ASSERT_TRUE(other.Hold(0, true, {}));
    EXPECT_FALSE(other.Take("p", head.packet.token));
}

TEST(PacketCapture, ObserveBothDirectionsAndRespectDrops) {
    PacketCapture capture;
    const std::vector<uint32_t> ids{7};
    capture.Drain(true);
    capture.SetDrops(true, ids);
    EXPECT_TRUE(capture.Hold(7, true, {}));
    EXPECT_FALSE(capture.Hold(7, false, {}));
    auto events = capture.Drain(false);
    EXPECT_EQ(events.size(), 2u);
    EXPECT_TRUE(events.at(0).outgoing);
    EXPECT_FALSE(events.at(1).outgoing);
    capture.SetDrops(true, {});
    EXPECT_FALSE(capture.Hold(7, true, {}));
    EXPECT_TRUE(capture.Drain(false).empty());
}
