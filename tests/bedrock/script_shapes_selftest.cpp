#include "client/systems/multiplayer/bedrock/ScriptShapePackets.hpp"
#include "network/Stream.hpp"
#include "protocol/Packets.hpp"

#include <gtest/gtest.h>
#include <bit>
#include <string_view>
#include <vector>

namespace {
    using namespace perlin;
    using entity::ScriptShapes;

    // Writes the packet as the game does, so that a mistake of the generated writer cannot hide one of
    // the generated reader.
    struct Bytes {
        std::vector<uint8_t> data;

        Bytes& Byte(int value) {
            data.push_back(static_cast<uint8_t>(value));
            return *this;
        }
        Bytes& Float(float value) {
            const auto bits = std::bit_cast<uint32_t>(value);
            for (int shift = 0; shift < 32; shift += 8)
                Byte(static_cast<int>(bits >> shift) & 0xFF);
            return *this;
        }
        Bytes& Vector(float x, float y, float z) {
            return Float(x).Float(y).Float(z);
        }
        Bytes& Text(std::string_view text) {
            Byte(static_cast<int>(text.size()));
            data.insert(data.end(), text.begin(), text.end());
            return *this;
        }
        Bytes& Colour(uint32_t argb) {
            for (int shift = 0; shift < 32; shift += 8)
                Byte(static_cast<int>(argb >> shift) & 0xFF);
            return *this;
        }
    };

    class ScriptShapePackets : public testing::Test {
    protected:
        void SetUp() override {
            before = net::context::Protocol();
        }
        void TearDown() override {
            net::context::SetProtocol(before);
        }

        bool Receive(int protocol, const Bytes& bytes) {
            net::context::SetProtocol(protocol);
            net::ReadStream stream(bytes.data.data(), bytes.data.size());
            proto::ServerScriptDebugDrawerPacket packet;
            if (!proto::Read(stream, packet) || stream.remaining() != 0)
                return false;
            bedrock::ApplyScriptShapes(shapes, packet, now);
            return true;
        }

        ScriptShapes::Drawing Draw(int dimension = 0, ScriptShapes::Clock::duration later = {}) {
            ScriptShapes::Drawing out;
            shapes.Draw(
                dimension, glm::dvec3(0.0),
                [](int64_t id) -> std::optional<glm::dvec3> {
                    return id == -7 ? std::optional(glm::dvec3(100, 0, 0)) : std::nullopt;
                },
                now + later, out);
            return out;
        }

        ScriptShapes shapes;
        ScriptShapes::Clock::time_point now{std::chrono::hours(1)};
        int before = 0;
    };

    // A text that lasts two seconds, sent the way each protocol lays it out.
    Bytes TextShape(int protocol) {
        Bytes b;
        b.Byte(1).Byte(5);
        b.Byte(1).Byte(4);
        b.Byte(1).Vector(1, 2, 3);
        b.Byte(1).Float(2);
        b.Byte(0);
        b.Byte(1).Float(2);
        if (protocol >= 975)
            b.Byte(1).Float(64);
        b.Byte(1).Colour(0xFF112233u);
        b.Byte(1).Byte(0);
        b.Byte(0);
        b.Byte(2).Text("Hold :_input_key.jump:");
        if (protocol >= 975) {
            b.Byte(0).Byte(1).Colour(0x80000000u);
            if (protocol >= 2193)
                b.Float(1.5f);
            b.Byte(1).Byte(1).Byte(1);
        }
        return b;
    }

    TEST_F(ScriptShapePackets, ReadsATextOfEveryProtocol) {
        for (const int protocol : {944, 975, 1001, 2168, 2193, 2225, 2259}) {
            SCOPED_TRACE(protocol);
            shapes.Clear();
            ASSERT_TRUE(Receive(protocol, TextShape(protocol)));
            const auto drawing = Draw();
            ASSERT_EQ(drawing.labels.size(), 1u);
            const auto& label = drawing.labels.front();
            EXPECT_EQ(label.text, "Hold :_input_key.jump:");
            EXPECT_EQ(label.at, glm::dvec3(1, 2, 3));
            EXPECT_FLOAT_EQ(label.scale, 2.0f);
            EXPECT_EQ(label.colour, 0xFF332211u);
            EXPECT_FALSE(label.orientation.has_value());
            EXPECT_TRUE(Draw(0, std::chrono::seconds(3)).Empty()) << "its two seconds are over";
        }
    }

    // The common part of a shape without optional values, for the current protocol.
    Bytes Plain(int id, int type, int payload) {
        Bytes b;
        b.Byte(1).Byte(id).Byte(1).Byte(type);
        for (int absent = 0; absent < 8; ++absent)
            b.Byte(0);
        b.Byte(payload);
        return b;
    }

    TEST_F(ScriptShapePackets, DrawsEveryForm) {
        ASSERT_TRUE(Receive(2259, Plain(1, 0, 4).Vector(0, 5, 0)));
        ASSERT_EQ(Draw().lines.size(), 1u);
        EXPECT_EQ(Draw().lines.front().b, glm::dvec3(0, 5, 0));
        shapes.Clear();
        ASSERT_TRUE(Receive(2259, Plain(1, 1, 3).Vector(1, 2, 3)));
        EXPECT_EQ(Draw().lines.size(), 12u) << "the edges of a box";
        shapes.Clear();
        ASSERT_TRUE(Receive(2259, Plain(1, 2, 5).Byte(8)));
        EXPECT_EQ(Draw().lines.size(), 24u) << "three rings";
        shapes.Clear();
        ASSERT_TRUE(Receive(2259, Plain(1, 3, 5).Byte(8)));
        EXPECT_EQ(Draw().lines.size(), 8u) << "one ring";
        shapes.Clear();
        ASSERT_TRUE(Receive(2259, Plain(1, 5, 1).Byte(1).Vector(0, 0, 4).Byte(0).Byte(0).Byte(1).Byte(4)));
        EXPECT_EQ(Draw().lines.size(), 9u) << "a shaft and a head of four sides";
        shapes.Clear();
        ASSERT_TRUE(Receive(2259, Plain(1, 6, 6).Float(1).Float(1).Float(1).Float(1).Float(2).Byte(6)));
        EXPECT_EQ(Draw().lines.size(), 18u) << "a cylinder";
        shapes.Clear();
        ASSERT_TRUE(Receive(2259, Plain(1, 7, 7).Float(2).Byte(0).Float(3)));
        EXPECT_EQ(Draw().lines.size(), 8u) << "a pyramid";
        shapes.Clear();
        ASSERT_TRUE(Receive(2259, Plain(1, 8, 8).Vector(1, 2, 3).Byte(8)));
        EXPECT_EQ(Draw().lines.size(), 24u) << "an ellipsoid";
        shapes.Clear();
        ASSERT_TRUE(Receive(2259, Plain(1, 9, 9).Float(1).Float(1).Float(2).Byte(6)));
        EXPECT_EQ(Draw().lines.size(), 12u) << "a cone";
    }

    TEST_F(ScriptShapePackets, AShapeWithoutATypeIsRemoved) {
        ASSERT_TRUE(Receive(2259, Plain(1, 0, 4).Vector(0, 5, 0)));
        Bytes remove;
        remove.Byte(1).Byte(1);
        for (int absent = 0; absent < 9; ++absent)
            remove.Byte(0);
        remove.Byte(0);
        ASSERT_TRUE(Receive(2259, remove));
        EXPECT_TRUE(shapes.Empty());
    }

    TEST_F(ScriptShapePackets, AnUpdateKeepsWhatItLeavesOut) {
        ASSERT_TRUE(Receive(2259, TextShape(2259)));
        ASSERT_TRUE(Receive(2259, Plain(5, 4, 0)));
        const auto drawing = Draw();
        ASSERT_EQ(drawing.labels.size(), 1u);
        EXPECT_EQ(drawing.labels.front().text, "Hold :_input_key.jump:");
        EXPECT_EQ(drawing.labels.front().at, glm::dvec3(1, 2, 3));
    }

    TEST_F(ScriptShapePackets, FollowsItsActorAndStaysInItsDimension) {
        Bytes b;
        b.Byte(1).Byte(1).Byte(1).Byte(0).Byte(1).Vector(1, 0, 0);
        for (int absent = 0; absent < 5; ++absent)
            b.Byte(0);
        b.Byte(1).Byte(2);  // the Nether
        b.Byte(1).Byte(13); // actor -7
        b.Byte(4).Vector(1, 1, 0);
        ASSERT_TRUE(Receive(2259, b));
        EXPECT_TRUE(Draw(0).Empty());
        const auto drawing = Draw(1);
        ASSERT_EQ(drawing.lines.size(), 1u);
        EXPECT_EQ(drawing.lines.front().a, glm::dvec3(101, 0, 0));
        EXPECT_EQ(drawing.lines.front().b, glm::dvec3(101, 1, 0));
    }
}
