// Build with -std=c++23 -Isrc -DPERLIN_JAVA_TEST_ZLIB and -lz.
#include "network/java/BetaProtocol.hpp"
#include "network/java/JavaTarget.hpp"
#include <cassert>

using namespace perlin::java;

static beta::Packet DecodeOne(const Writer& wire, int dimension = 0) {
    const std::span<const uint8_t> bytes(wire.bytes);
    for (size_t i = 0; i < bytes.size(); ++i) {
        Reader partial{bytes.first(i)};
        const auto packet = beta::Read(partial, dimension);
        assert(!partial.ok && packet.error.empty());
    }
    Reader r{bytes};
    auto packet = beta::Read(r, dimension);
    assert(r.ok && !r.Remaining() && packet.error.empty());
    return packet;
}

int main() {
    assert(Target("test", TargetProtocol::Beta173) == "beta://test");
    assert(ProtocolForTarget("beta://test") == TargetProtocol::Beta173);
    assert(beta::Handshake("A") == Bytes({2, 0, 1, 0, 65}));
    assert(beta::Login("A") == Bytes({1, 0, 0, 0, 14, 0, 1, 0, 65, 0, 0, 0, 0, 0, 0, 0, 0, 0}));
    assert(DecodeOne(Writer{beta::Handshake("-")}).handshake);
    Writer login;
    login.U8(1);
    login.U32(153);
    beta::Text(login, "");
    login.U64(42);
    login.U8(255);
    auto joined = DecodeOne(login);
    assert(joined.join && joined.player == 153 && joined.dimension == -1);
    Writer chat;
    chat.U8(3);
    beta::Text(chat, "雪 🌲");
    auto message = DecodeOne(chat);
    Reader text{message.out.bytes};
    assert(text.String() == "\"雪 🌲\"");
    Writer movement;
    movement.F64(-12);
    movement.F64(64);
    movement.F64(72);
    movement.U8(1);
    auto move = beta::Encode(4, movement.bytes, 153);
    Reader pose{move};
    assert(pose.U8() == 11 && pose.F64() == -12 && pose.F64() == 64);
    assert(pose.F64() == 65.62 && pose.F64() == 72 && pose.U8() == 1 && !pose.Remaining());

    constexpr int count = 32768, src = (3 * 16 + 2) * 128 + 65, dst = (65 * 16 + 2) * 16 + 3;
    Bytes raw(count * 5 / 2);
    raw[src] = 35;
    raw[count + src / 2] = 0xb0;
    raw[count * 3 / 2 + src / 2] = 0xc0;
    raw[count * 2 + src / 2] = 0xf0;
    unsigned long size = compressBound(raw.size());
    Bytes compressed(size);
    const int status = compress(compressed.data(), &size, raw.data(), raw.size());
    assert(status == Z_OK);
    compressed.resize(size);
    Writer chunk;
    chunk.U8(51);
    chunk.U32(-16);
    chunk.U16(0);
    chunk.U32(32);
    chunk.U8(15);
    chunk.U8(127);
    chunk.U8(15);
    chunk.U32(size);
    chunk.Raw(compressed);
    for (int dimension : {0, -1}) {
        auto packet = DecodeOne(chunk, dimension);
        Reader column{packet.out.bytes};
        assert(packet.id == 33 && int32_t(column.U32()) == -1 && column.U32() == 2);
        assert(column.U8() == 1 && column.U16() == 255);
        auto data = column.Array();
        assert(data.size() == (dimension ? 81920 : 98304) + 256);
        assert(data[2 * dst] == 0x3b && data[2 * dst + 1] == 2);
        assert(data[2 * count + dst / 2] == 0xc0);
        if (!dimension)
            assert(data[5 * count / 2 + dst / 2] == 0xf0);
    }
    chunk.bytes[11] = 16;
    Reader invalid{chunk.bytes};
    assert(!beta::Read(invalid, 0).error.empty());
}
