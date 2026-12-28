#pragma once
#include <array>
#include "../../../perlite/src/world/level/levelgen/beta/BetaClimate.hpp"
#include "network/java/JavaProtocol.hpp"
#include "util/JsonText.hpp"
#include "util/Utf8.hpp"
#ifdef PERLIN_JAVA_TEST_ZLIB
#include <zlib.h>
#else
#include <miniz.h>
#endif

namespace perlin::java::beta {
    // Protocol 14 is unframed. Commit a read only after every field is present.
    struct Packet {
        int id = -1;
        Writer out;
        Writer playerInfo, itemMetadata;
        std::string error;
        bool join = false, handshake = false;
        int64_t seed = 0;
        uint32_t player = 0;
        int dimension = 0;
    };

    inline std::string Text(Reader& r) {
        const auto n = r.U16();
        std::string value;
        for (int i = 0; r.ok && i < n; ++i) {
            char32_t c = r.U16();
            if (c >= 0xd800 && c <= 0xdbff && i + 1 < n) {
                const auto low = r.U16();
                ++i;
                c = low >= 0xdc00 && low <= 0xdfff ? 0x10000 + (c - 0xd800) * 1024 + low - 0xdc00 : 0xfffd;
            }
            AppendUtf8(value, c >= 0xd800 && c <= 0xdfff ? 0xfffd : c);
        }
        return value;
    }

    inline void Text(Writer& w, std::string_view value, size_t limit = 100) {
        std::u16string units;
        for (size_t i = 0; i < value.size() && units.size() < limit;) {
            const auto b = static_cast<uint8_t>(value[i++]);
            int extra = b < 128 ? 0 : b < 224 ? 1 : b < 240 ? 2 : 3;
            uint32_t cp = extra ? b & (63 >> extra) : b;
            while (extra-- && i < value.size())
                cp = (cp << 6) | (value[i++] & 63);
            if (cp > 65535) {
                if (units.size() + 2 > limit)
                    break;
                cp -= 65536;
                units.push_back(0xd800 + (cp >> 10));
                cp = 0xdc00 + (cp & 1023);
            }
            units.push_back(static_cast<char16_t>(cp));
        }
        w.U16(static_cast<uint16_t>(units.size()));
        for (auto unit : units)
            w.U16(unit);
    }

    inline Bytes Handshake(std::string_view name) {
        Writer w;
        w.U8(2);
        Text(w, name, 16);
        return std::move(w.bytes);
    }

    inline Bytes Login(std::string_view name) {
        Writer w;
        w.U8(1);
        w.U32(14);
        Text(w, name, 16);
        w.U64(0);
        w.U8(0);
        return std::move(w.bytes);
    }

    inline void Slot(Reader& r, Writer& w, bool inbound) {
        const auto item = r.U16();
        w.U16(item);
        if (item != 65535) {
            w.Raw(r.Raw(3));
            if (inbound)
                w.U8(0); // Empty NBT
        }
    }

    inline Bytes Encode(uint32_t id, std::span<const uint8_t> body, uint32_t player) {
        Reader r{body};
        Writer w;
        switch (id) {
        case 1:
            w.U8(3);
            Text(w, r.String());
            break;
        case 2:
            w.U8(7);
            w.U32(player);
            w.U32(r.Var());
            w.U8(r.Var() == 1);
            break;
        case 3:
        case 4:
        case 5:
        case 6:
            w.U8(id + 7);
            if (id == 4 || id == 6) {
                w.F64(r.F64());
                const auto feet = r.F64();
                w.F64(feet);
                w.F64(feet + 1.62);
                w.F64(r.F64());
            }
            if (id >= 5)
                w.Raw(r.Raw(8));
            w.U8(r.U8());
            break;
        case 7:
        case 8: {
            w.U8(id + 7);
            if (id == 7)
                w.U8(r.Var());
            int x, y, z;
            r.Position(x, y, z);
            w.U32(x);
            w.U8(y);
            w.U32(z);
            w.U8(r.U8());
            if (id == 8)
                Slot(r, w, false);
            break;
        }
        case 9:
            w.U8(16);
            w.U16(r.U16());
            break;
        case 10:
            w.U8(18);
            w.U32(player);
            w.U8(1);
            break;
        case 11: {
            r.Var();
            const auto action = r.Var();
            if (action > 1)
                return {};
            w.U8(19);
            w.U32(player);
            w.U8(action + 1);
            break;
        }
        case 13:
        case 14:
        case 15:
            w.U8(id == 15 ? 106 : id + 88);
            if (id == 14) {
                w.Raw(r.Raw(6));
                const auto mode = r.U8();
                if (mode > 1)
                    return {};
                w.U8(mode);
                Slot(r, w, false);
            } else
                w.Raw(body);
            break;
        case 18: {
            int x, y, z;
            r.Position(x, y, z);
            w.U8(130);
            w.U32(x);
            w.U16(y);
            w.U32(z);
            for (int i = 0; i < 4; ++i)
                Text(w, r.String(), 15);
            break;
        }
        case 22:
            if (r.Var() == 0) {
                w.U8(9);
                w.U8(0);
            }
            break;
        }
        return r.ok ? std::move(w.bytes) : Bytes{};
    }

    inline void Column(Reader& r, Packet& packet, bool sky, const server::beta::BetaClimate* climate = nullptr) {
        const int x = int32_t(r.U32()), y = int16_t(r.U16()), z = int32_t(r.U32());
        const int dx = r.U8() + 1, dy = r.U8() + 1, dz = r.U8() + 1;
        const auto size = r.U32();
        if (!r.ok)
            return;
        if (size > kMaxPacket || (x & 15) + dx > 16 || (z & 15) + dz > 16 || y < 0 || y + dy > 128) {
            packet.error = "Invalid Beta chunk bounds";
            return;
        }
        const auto compressed = r.Raw(size);
        if (!r.ok)
            return;
        const int count = dx * dy * dz;
        Bytes raw(count * 5 / 2);
        unsigned long length = static_cast<unsigned long>(raw.size());
#ifdef PERLIN_JAVA_TEST_ZLIB
        const bool ok = uncompress(raw.data(), &length, compressed.data(), size) == Z_OK;
#else
        const bool ok = mz_uncompress(raw.data(), &length, compressed.data(), size) == MZ_OK;
#endif
        if (!ok || length != raw.size() || (count & 1)) {
            packet.error = "Invalid Beta chunk data";
            return;
        }
        const auto nibble = [&](int plane, int i) {
            return (raw[count + plane * (count / 2) + i / 2] >> ((i & 1) * 4)) & 15;
        };
        auto& w = packet.out;
        w.U32(x >> 4);
        w.U32(z >> 4);
        const bool full = count == 32768;
        packet.id = full ? 0x21 : 0x22;
        Bytes data;
        if (full) {
            w.U8(1);
            w.U16(255);
            data.resize(2 * count + (sky ? 2 : 1) * (count / 2));
        } else
            w.Var(count);
        for (int i = 0; i < dx; ++i)
            for (int k = 0; k < dz; ++k)
                for (int j = 0; j < dy; ++j) {
                    const int src = (i * dz + k) * dy + j;
                    const int state = (raw[src] << 4) | nibble(0, src);
                    if (!full) {
                        w.U16((((x & 15) + i) << 12) | (((z & 15) + k) << 8) | (y + j));
                        w.Var(state);
                        continue;
                    }
                    const int dst = (j * 16 + k) * 16 + i;
                    data[2 * dst] = state & 255;
                    data[2 * dst + 1] = state >> 8;
                    for (int p = 0; p <= int(sky); ++p)
                        data[2 * count + p * count / 2 + dst / 2] |= nibble(p + 1, src) << ((dst & 1) * 4);
                }
        if (full) {
            // Java chunk tails are z-major. The generator stores x-major columns.
            if (sky && climate) {
                const auto weather = climate->Weather(x, z);
                for (int k = 0; k < 16; ++k)
                    for (int i = 0; i < 16; ++i)
                        data.push_back(weather.biome[i * 16 + k]);
            } else
                data.insert(data.end(), 256, sky ? 1 : 8);
            w.Array(data);
        }
    }

    inline void Metadata(Reader& r, Packet& p) {
        while (r.ok) {
            auto key = r.U8();
            if (key == 127)
                return;
            switch (key >> 5) {
            case 0: {
                const auto value = r.U8();
                if (key == 0) {
                    p.out.U8(0);
                    p.out.U8(value & 3);
                } else if (key == 16 || key == 17) {
                    // Shared byte slots include sheep colour/shearing, wolf flags,
                    // pig saddle, slime size and the creeper fuse/charge.
                    p.out.U8(key);
                    p.out.U8(value);
                }
                break;
            }
            case 1:
                r.Raw(2);
                break;
            case 2:
            case 3:
                r.Raw(4);
                break;
            case 4:
                Text(r);
                break;
            case 5:
                r.Raw(5);
                break;
            case 6:
                r.Raw(12);
                break;
            default:
                p.error = "Unknown Beta metadata type";
                return;
            }
        }
    }

    inline Packet Read(Reader& r, int dimension, const server::beta::BetaClimate* climate = nullptr) {
        Packet p;
        auto& w = p.out;
        const auto type = r.U8();
        switch (type) {
        case 0:
            break;
        case 1:
            p.join = true;
            p.id = 1;
            p.player = r.U32();
            Text(r);
            p.seed = static_cast<int64_t>(r.U64());
            p.dimension = int8_t(r.U8());
            w.U32(p.player);
            w.U8(0);
            w.U8(p.dimension);
            w.U8(2);
            w.U8(20);
            w.String("default");
            w.U8(0);
            break;
        case 2:
            p.handshake = true;
            if (Text(r) != "-" && r.ok)
                p.error = "This server requires the retired Beta authentication service";
            break;
        case 3:
            p.id = 2;
            w.String(json::Quote(Text(r)));
            w.U8(0);
            break;
        case 4: {
            p.id = 3;
            const auto time = r.U64();
            w.U64(time);
            w.U64(time);
            break;
        }
        case 5: {
            p.id = 4;
            w.Var(r.U32());
            w.U16(r.U16());
            const auto item = r.U16();
            const auto damage = r.U16();
            w.U16(item);
            if (item != 65535) {
                w.U8(1);
                w.U16(damage);
                w.U8(0);
            }
            break;
        }
        case 6:
        case 53: {
            const int x = int32_t(r.U32()), y = type == 6 ? int32_t(r.U32()) : r.U8(), z = int32_t(r.U32());
            p.id = type == 6 ? 5 : 0x23;
            w.Position(x, y, z);
            if (type == 53) {
                const int block = r.U8();
                w.Var(block * 16 + (r.U8() & 15));
            }
            break;
        }
        case 8:
            p.id = 6;
            w.F32(int16_t(r.U16()));
            w.Var(20);
            w.F32(5);
            break;
        case 9:
            p.id = 7;
            p.dimension = int8_t(r.U8());
            w.U32(p.dimension);
            w.U8(2);
            w.U8(0);
            w.String("default");
            break;
        case 13:
            p.id = 8;
            w.F64(r.F64());
            r.F64(); // Stance precedes feet only in the clientbound packet.
            w.Raw(r.Raw(24));
            r.U8();
            w.U8(0);
            break;
        case 17: {
            const auto entity = r.U32();
            const auto action = r.U8();
            const int x = int32_t(r.U32()), y = r.U8(), z = int32_t(r.U32());
            if (action == 0) {
                p.id = 0x0a;
                w.Var(entity);
                w.Position(x, y, z);
            }
            break;
        }
        case 18: {
            const auto entity = r.U32();
            const auto action = r.U8();
            if (action == 1 || action == 2 || action == 3) {
                p.id = 0x0b;
                w.Var(entity);
                w.U8(action - 1);
            }
            break;
        }
        case 20: {
            p.id = 0x0c;
            const auto entity = r.U32();
            // The later player spawn packet gets its name from the player list.
            auto& info = p.playerInfo;
            info.Var(0);
            info.Var(1);
            info.U64(0);
            info.U64(entity);
            info.String(Text(r));
            info.U32(0); // No properties, survival, zero latency, default display name.
            w.Var(entity);
            w.U64(0);
            w.U64(entity);
            w.Raw(r.Raw(16));
            w.U8(127);
            break;
        }
        case 21: {
            p.id = 0x0e;
            const auto entity = r.U32();
            w.Var(entity);
            w.U8(2);
            auto& meta = p.itemMetadata;
            meta.Var(entity);
            meta.U8((5 << 5) | 10);
            meta.Raw(r.Raw(5));
            meta.U8(0);
            meta.U8(127);
            w.Raw(r.Raw(12));
            w.U16(0);
            w.U32(1);
            for (int i = 0; i < 3; ++i)
                w.U16(int8_t(r.U8()) * 800);
            break;
        }
        case 22:
            p.id = 0x0d;
            w.Var(r.U32());
            w.Var(r.U32());
            break;
        case 23: {
            p.id = 0x0e;
            w.Var(r.U32());
            const auto kind = r.U8();
            const bool cart = kind >= 10 && kind <= 12;
            const bool falling = kind == 70 || kind == 71;
            w.U8(cart ? 10 : falling ? 70 : kind);
            w.Raw(r.Raw(12));
            w.U16(0);
            const auto owner = r.U32();
            const uint32_t data = cart ? kind - 10 : falling ? kind - 70 + 12 : owner;
            w.U32(data);
            // Input length depends on the original field. A translated
            // variant may require a velocity even when Beta omitted it.
            if (int32_t(owner) > 0) {
                const auto velocity = r.Raw(6);
                if (int32_t(data) > 0)
                    w.Raw(velocity);
            } else if (int32_t(data) > 0) {
                w.U32(0);
                w.U16(0);
            }
            break;
        }
        case 24: {
            p.id = 0x0f;
            w.Var(r.U32());
            w.Raw(r.Raw(13));
            const auto yaw = r.U8();
            w.U8(yaw);
            w.U8(r.U8());
            w.U8(yaw);
            w.U32(0);
            w.U16(0);
            Metadata(r, p);
            w.U8(127);
            break;
        }
        case 25: {
            p.id = 0x10;
            w.Var(r.U32());
            w.String(Text(r));
            const int x = int32_t(r.U32()), y = int32_t(r.U32()), z = int32_t(r.U32());
            w.Position(x, y, z);
            w.U8(r.U32() & 3);
            break;
        }
        case 28:
            p.id = 0x12;
            w.Var(r.U32());
            w.Raw(r.Raw(6));
            break;
        case 29:
            p.id = 0x13;
            w.Var(1);
            w.Var(r.U32());
            break;
        case 30:
            r.Raw(4);
            break;
        case 31:
        case 32:
        case 33:
        case 34:
            p.id = 0x15 + type - 31;
            w.Var(r.U32());
            w.Raw(r.Raw(std::array{3, 2, 5, 14}[type - 31]));
            w.U8(0);
            break;
        case 38:
            p.id = 0x1a;
            w.Raw(r.Raw(5));
            break;
        case 39:
            p.id = 0x1b;
            w.Raw(r.Raw(8));
            w.U8(0);
            break;
        case 40:
            p.id = 0x1c;
            w.Var(r.U32());
            Metadata(r, p);
            w.U8(127);
            break;
        case 50:
            w.Raw(r.Raw(8));
            if (!r.U8()) {
                p.id = 0x21;
                w.U8(1);
                w.U16(0);
                w.Var(0);
            }
            break;
        case 51:
            Column(r, p, dimension == 0, climate);
            break;
        case 52: {
            p.id = 0x22;
            w.Raw(r.Raw(8));
            const auto n = r.U16();
            auto coords = r.Raw(n * 2), ids = r.Raw(n), meta = r.Raw(n);
            w.Var(n);
            for (int i = 0; r.ok && i < n; ++i) {
                w.Raw(coords.subspan(i * 2, 2));
                w.Var(ids[i] * 16 + (meta[i] & 15));
            }
            break;
        }
        case 54: {
            const int x = int32_t(r.U32()), y = int16_t(r.U16()), z = int32_t(r.U32());
            p.id = 0x24;
            w.Position(x, y, z);
            w.Raw(r.Raw(2));
            w.Var(0); // Beta resolves the block from the world at this position.
            break;
        }
        case 60: {
            p.id = 0x27;
            for (int i = 0; i < 3; ++i)
                w.F32(static_cast<float>(r.F64()));
            w.F32(r.F32());
            const auto count = r.U32();
            if (count > kMaxPacket / 3) {
                p.error = "Invalid Beta explosion size";
                break;
            }
            w.U32(count);
            w.Raw(r.Raw(count * 3));
            w.U64(0);
            w.U32(0);
            break;
        }
        case 61: {
            p.id = 0x28;
            w.U32(r.U32());
            const int x = int32_t(r.U32()), y = r.U8(), z = int32_t(r.U32());
            w.Position(x, y, z);
            w.U32(r.U32());
            w.U8(0);
            break;
        }
        case 70:
            p.id = 0x2b;
            w.U8(r.U8());
            w.F32(0);
            break;
        case 71:
            p.id = 0x2c;
            w.Var(r.U32());
            w.Raw(r.Raw(13));
            break;
        case 100: {
            p.id = 0x2d;
            w.U8(r.U8());
            const auto kind = r.U8();
            const auto title = r.Raw(r.U16());
            constexpr std::array kinds{"minecraft:chest", "minecraft:crafting_table",
                                       "minecraft:furnace", "minecraft:dispenser"};
            w.String(kinds[kind < kinds.size() ? kind : 0]);
            w.String(json::Quote(std::string(title.begin(), title.end())));
            w.U8(r.U8());
            break;
        }
        case 101:
            p.id = 0x2e;
            w.U8(r.U8());
            break;
        case 103:
            p.id = 0x2f;
            w.Raw(r.Raw(3));
            Slot(r, w, true);
            break;
        case 104: {
            p.id = 0x30;
            w.U8(r.U8());
            const auto n = r.U16();
            w.U16(n);
            for (int i = 0; r.ok && i < n; ++i)
                Slot(r, w, true);
            break;
        }
        case 105:
            p.id = 0x31;
            w.Raw(r.Raw(5));
            break;
        case 106:
            p.id = 0x32;
            w.Raw(r.Raw(4));
            break;
        case 130: {
            p.id = 0x33;
            const int x = int32_t(r.U32()), y = int16_t(r.U16()), z = int32_t(r.U32());
            w.Position(x, y, z);
            for (int i = 0; i < 4; ++i)
                w.String(json::Quote(Text(r)));
            break;
        }
        case 131: {
            const auto item = r.U16(), map = r.U16();
            const auto data = r.Raw(r.U8());
            if (!r.ok || item != 358 || data.empty())
                break;
            // Beta sends one vertical pixel strip or a replacement marker list.
            w.Var(map);
            w.U8(3);
            if (data[0] == 0 && data.size() >= 4 && data[1] < 128 && data[2] + data.size() - 3 <= 128) {
                w.Var(0);
                w.U8(1);
                w.U8(static_cast<uint8_t>(data.size() - 3));
                w.U8(data[1]);
                w.U8(data[2]);
                w.Var(static_cast<uint32_t>(data.size() - 3));
                w.Raw(data.subspan(3));
            } else if (data[0] == 1 && (data.size() - 1) % 3 == 0) {
                w.Var(static_cast<uint32_t>((data.size() - 1) / 3));
                w.Raw(data.subspan(1));
                w.U8(0);
            } else {
                break;
            }
            p.id = 0x34;
            break;
        }
        case 200:
            r.Raw(5);
            break;
        case 255:
            p.error = Text(r);
            if (!r.ok)
                p.error.clear();
            else if (p.error.empty())
                p.error = "Beta server disconnected";
            break;
        default:
            p.error = "Unsupported Beta packet " + std::to_string(type);
        }
        return p;
    }
}
