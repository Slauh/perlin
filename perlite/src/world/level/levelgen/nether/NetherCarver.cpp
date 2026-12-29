#include "world/level/levelgen/nether/NetherCarver.hpp"
#include "world/level/levelgen/nether/NetherNoise.hpp"
#include "world/level/levelgen/bedrock/Random.hpp"
#include "world/level/block/BlockCatalog.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace perlin::server::nether {
    namespace {
        using Random = bedrock::MersenneTwister;
        constexpr float pi = std::numbers::pi_v<float>;
        float Wave(float angle, bool cosine = false) {
            static const auto table = [] {
                std::array<float, 65536> values;
                for (size_t i = 0; i < values.size(); ++i)
                    values[i] = float(std::sin(i * (2 * std::numbers::pi / 65536)));
                return values;
            }();
            return table[uint16_t(int(angle * 10430.378f + (cosine ? 16384.f : 0.f)))];
        }
        struct Material {
            uint16_t rock, dirt, coarse, grass, lava, flowing;
        };
        struct Carver {
            int bx, bz;
            std::span<uint16_t> blocks;
            const Material& ids;
            uint16_t& At(int x, int y, int z) {
                return blocks[(x * 16 + z) * kHeight + y];
            }
            bool Lava(int x, int y, int z) {
                if (y < 0 || y >= kHeight)
                    return false;
                auto id = At(x, y, z);
                return id == ids.lava || id == ids.flowing;
            }
            bool Step(float x, float y, float z, float hr, float vr) {
                const int x0 = std::max(0, int(std::floor(x - hr)) - bx - 1),
                          x1 = std::min(15, int(std::floor(x + hr)) - bx);
                const int z0 = std::max(0, int(std::floor(z - hr)) - bz - 1),
                          z1 = std::min(15, int(std::floor(z + hr)) - bz);
                const int y0 = std::max(2, int(std::floor(y - vr))),
                          y1 = std::min(119, int(std::floor(y + vr)));
                // Only the shell obstructs the cut. Interior lava is left intact.
                for (int u = x0; u <= x1; ++u)
                    for (int v = z0; v <= z1; ++v) {
                        if (u == x0 || u == x1 || v == z0 || v == z1) {
                            for (int h = y1 + 2; h >= y0 - 2; --h)
                                if (Lava(u, h, v))
                                    return false;
                        } else if (y1 + 2 >= y0 - 2 && (Lava(u, y1 + 2, v) || Lava(u, y0 - 2, v)))
                            return false;
                    }
                for (int u = x0; u <= x1; ++u)
                    for (int v = z0; v <= z1; ++v) {
                        const float dx = (float(bx + u) + 0.5f - x) / hr,
                                    dz = (float(bz + v) + 0.5f - z) / hr;
                        for (int h = y1; h >= y0 - 1; --h) {
                            const float dy = (h + 0.5f - y) / vr;
                            if (dy <= -0.7f || (dy * dy + dx * dx) + dz * dz >= 1)
                                continue;
                            auto& id = At(u, h + 1, v);
                            if (id == ids.rock || id == ids.dirt || id == ids.coarse || id == ids.grass)
                                id = 0;
                        }
                    }
                return true;
            }
            void Tunnel(Random& parent, float x, float y, float z, float thickness, float yaw, float pitch,
                        float scale, int start, int length) {
                Random r(parent.NextU32() >> 1);
                const bool room = start == -1;
                if (length <= 0)
                    length = 112 - r.NextInt(28);
                if (room)
                    start = length / 2;
                const int split = r.NextInt(length / 2) + length / 4;
                const float damp = r.NextInt(6) == 0 ? 0.92f : 0.7f;
                const float cx = float(bx + 8), cz = float(bz + 8), reach = thickness + 2 + 16;
                float drift = 0, turn = 0;
                for (int i = start; i < length; ++i) {
                    const float radius = Wave(i * pi / length) * thickness + 1.5f;
                    const float flat = Wave(pitch, true);
                    x += Wave(yaw, true) * flat;
                    y += Wave(pitch);
                    z += Wave(yaw) * flat;
                    pitch = pitch * damp + drift * 0.1f;
                    yaw += turn * 0.1f;
                    const float a = r.NextFloat(), b = r.NextFloat(), c = r.NextFloat();
                    const float d = r.NextFloat(), e = r.NextFloat(), f = r.NextFloat();
                    drift = (c * (a - b)) * 2 + 0.9f * drift;
                    turn = (f * (d - e)) * 4 + 0.75f * turn;
                    if (!room) {
                        if (thickness > 1 && i == split) {
                            for (float side : {-1.5707964f, 1.5707964f}) {
                                float size = r.NextFloat() * 0.5f + 0.5f;
                                Tunnel(r, x, y, z, size, yaw + side, pitch / 3, 1, split, length);
                            }
                            return;
                        }
                        if (r.NextInt(4) == 0)
                            continue;
                    }
                    const float dx = x - cx, dz = z - cz, left = float(length - i);
                    if ((dx * dx + dz * dz) - left * left > reach * reach)
                        return;
                    const float span = radius + radius;
                    if (x < cx - 16 - span || z < cz - 16 - span || x > cx + 16 + span || z > cz + 16 + span)
                        continue;
                    if (Step(x, y, z, radius, scale * radius) && room)
                        return;
                }
            }
            void Start(uint32_t seed, int sx, int sz) {
                // Reject empty sources without constructing a full MT state.
                // Adjacent chunks share 272 of the 289 source seeds. Cache only exact misses.
                static thread_local std::array<uint64_t, 2048> empty{};
                auto& slot = empty[(seed * 2654435761u) >> 21];
                const auto tag = uint64_t(seed) + 1;
                if (slot == tag)
                    return;
                auto words = Random::LeadingWords<4>(seed);
                int count = int(words[2] % (words[1] % (words[0] % 10 + 1) + 1));
                if (!count || words[3] % 5) {
                    slot = tag;
                    return;
                }
                Random r(seed);
                r.Skip(4);
                while (count--) {
                    float z = float(sz * 16 + r.NextInt(16));
                    float y = float(r.NextInt(128));
                    float x = float(sx * 16 + r.NextInt(16));
                    int tunnels = 1;
                    if (!r.NextInt(4)) {
                        const float size = r.NextFloat() * 6 + 1;
                        Tunnel(r, x, y, z, size, 0, 0, 0.5f, -1, -1);
                        tunnels = r.NextInt(4) + 1;
                    }
                    while (tunnels--) {
                        const float f = r.NextFloat() * pi, g = r.NextFloat() - 0.5f;
                        const float a = r.NextFloat(), b = r.NextFloat(), size = b + (a + a);
                        Tunnel(r, x, y, z, size + size, f + f, (g + g) * 0.125f, 0.5f, 0, 0);
                    }
                }
            }
        };
    }
    void CarveCaves(uint32_t seed, int cx, int cz, std::span<uint16_t> blocks) {
        const auto& catalog = BlockCatalog::Instance();
        static const Material ids{catalog.DefaultBlock("netherrack"),  catalog.DefaultBlock("dirt"),
                                  catalog.DefaultBlock("coarse_dirt"), catalog.DefaultBlock("grass_block"),
                                  catalog.DefaultBlock("lava"),        catalog.DefaultBlock("flowing_lava")};
        Carver carver{cx * 16, cz * 16, blocks, ids};
        const auto multipliers = bedrock::LargeFeatureMultipliers(seed);
        for (int sx = cx - 8; sx <= cx + 8; ++sx)
            for (int sz = cz - 8; sz <= cz + 8; ++sz)
                carver.Start(bedrock::DecorationSeed(seed, multipliers, sx, sz), sx, sz);
    }
}
