#include "BetaTerrain.hpp"
#include <numbers>

namespace perlin::server::beta {
    namespace {
        constexpr float pi = std::numbers::pi_v<float>;
        struct Caves {
            int baseX, baseZ;
            Blocks& blocks;
            Random source;
            bool nether;

            bool Cut(double x, double y, double z, double radius, double height) {
                x -= baseX;
                z -= baseZ;
                const int left = std::max(0, static_cast<int>(std::floor(x - radius)) - 1);
                const int right = std::min(16, static_cast<int>(std::floor(x + radius)) + 1);
                const int start = std::max(0, static_cast<int>(std::floor(z - radius)) - 1);
                const int end = std::min(16, static_cast<int>(std::floor(z + radius)) + 1);
                const int bottom = std::max(1, static_cast<int>(std::floor(y - height)) - 1);
                const int top = std::min(120, static_cast<int>(std::floor(y + height)) + 1);
                for (int i = left; i < right; ++i)
                    for (int j = start; j < end; ++j)
                        for (int h = top + 1; h >= bottom - 1; --h) {
                            if (blocks[Index(i, h, j)] == (nether ? 11 : 9))
                                return false;
                            if (h > bottom && i > left && i < right - 1 && j > start && j < end - 1)
                                h = bottom;
                        }
                for (int i = left; i < right; ++i)
                    for (int j = start; j < end; ++j) {
                        const double dx = (i + 0.5 - x) / radius, dz = (j + 0.5 - z) / radius;
                        if (dx * dx + dz * dz >= 1)
                            continue;
                        bool grass = false;
                        for (int h = top; h > bottom; --h) {
                            const double dy = (h - 0.5 - y) / height;
                            if (dy <= -0.7 || dx * dx + dy * dy + dz * dz >= 1)
                                continue;
                            auto& block = blocks[Index(i, h, j)];
                            if (nether) {
                                if (block == 87 || block == 2 || block == 3)
                                    block = 0;
                                continue;
                            }
                            grass |= block == 2;
                            if (block < 1 || block > 3)
                                continue;
                            block = h <= 10 ? 10 : 0;
                            auto& below = blocks[Index(i, h - 1, j)];
                            if (grass && !block && below == 3)
                                below = 2;
                        }
                    }
                return true;
            }

            void Tunnel(double x, double y, double z, float width, float yaw, float pitch, int step = 0,
                        int length = 0) {
                const bool primary = length == 0;
                Random r(source.NextLong());
                if (length == 0)
                    length = 112 - r.NextInt(28);
                const bool room = step == -1;
                if (room)
                    step = length / 2;
                const int branch = r.NextInt(length / 2) + length / 4;
                const bool steep = r.NextInt(6) == 0;
                float turn = 0, rise = 0;
                const auto jitter = [&] {
                    const float a = r.NextFloat(), b = r.NextFloat();
                    return (a - b) * r.NextFloat();
                };
                for (; step < length; ++step) {
                    const double radius = 1.5 + Trig(step * pi / length) * width;
                    const float horizontal = Trig(pitch, true);
                    x += Trig(yaw, true) * horizontal;
                    y += Trig(pitch);
                    z += Trig(yaw) * horizontal;
                    pitch = pitch * (steep ? 0.92f : 0.7f) + rise * 0.1f;
                    yaw += turn * 0.1f;
                    rise = rise * 0.9f + jitter() * 2;
                    turn = turn * 0.75f + jitter() * 4;
                    if (!room && step == branch && width > 1) {
                        Tunnel(x, y, z, r.NextFloat() * 0.5f + 0.5f, yaw - pi / 2, pitch / 3, step, length);
                        Tunnel(x, y, z, r.NextFloat() * 0.5f + 0.5f, yaw + pi / 2, pitch / 3, step, length);
                        return;
                    }
                    if (!room && r.NextInt(4) == 0)
                        continue;
                    const double dx = x - baseX - 8, dz = z - baseZ - 8, remaining = length - step,
                                 reach = width + 18;
                    if (dx * dx + dz * dz - remaining * remaining > reach * reach)
                        return;
                    if (std::abs(dx) > 16 + radius * 2 || std::abs(dz) > 16 + radius * 2)
                        continue;
                    if (Cut(x, y, z, radius, (room || (nether && primary)) ? radius / 2 : radius) && room)
                        return;
                }
            }

            void Start(int cx, int cz) {
                const int count = source.NextInt(source.NextInt(source.NextInt(nether ? 10 : 40) + 1) + 1);
                if (source.NextInt(nether ? 5 : 15) != 0)
                    return;
                for (int i = 0; i < count; ++i) {
                    const int x = cx * 16 + source.NextInt(16);
                    const int y = nether ? source.NextInt(128) : source.NextInt(source.NextInt(120) + 8);
                    const int z = cz * 16 + source.NextInt(16);
                    int tunnels = 1;
                    if (source.NextInt(4) == 0) {
                        Tunnel(x, y, z, 1 + source.NextFloat() * 6, 0, 0, -1);
                        tunnels += source.NextInt(4);
                    }
                    for (int n = 0; n < tunnels; ++n) {
                        const float yaw = source.NextFloat() * pi * 2;
                        const float pitch = (source.NextFloat() - 0.5f) / 4;
                        const float wide = source.NextFloat() * 2;
                        Tunnel(x, y, z, (wide + source.NextFloat()) * (nether ? 2 : 1), yaw, pitch);
                    }
                }
            }
        };
    }

    void Carve(int64_t seed, int cx, int cz, Blocks& blocks, bool nether) {
        Random r(seed);
        const auto odd = [&] {
            return r.NextLong() / 2 * 2 + 1;
        };
        const int64_t a = odd(), b = odd();
        for (int x = cx - 8; x <= cx + 8; ++x)
            for (int z = cz - 8; z <= cz + 8; ++z) {
                const auto local = bedrock::WrapAdd(bedrock::WrapMul(x, a), bedrock::WrapMul(z, b)) ^ seed;
                Caves{cx * 16, cz * 16, blocks, Random(local), nether}.Start(x, z);
            }
    }
}
