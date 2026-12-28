#include "BetaTerrain.hpp"

namespace perlin::server::beta {
    namespace {
        using Grid = std::array<double, 5 * 5 * 17>;
        template <size_t N>
        void Sample(const std::vector<Noise>& layers, std::array<double, N>& out, int x, int z, int size,
                    int height, double step, double vertical = 1, bool surface = false) {
            double frequency = 1;
            for (const Noise& layer : layers) {
                layer.Add(out.data(), size, height, x, z, step, vertical, frequency, surface);
                frequency *= 0.5;
            }
        }

        void Expand(const Grid& density, auto material, Blocks& blocks) {
            for (int ix = 0; ix < 16; ++ix)
                for (int iz = 0; iz < 16; ++iz) {
                    const int base = (ix / 4 * 5 + iz / 4) * 17;
                    const double u = (ix % 4) * 0.25, v = (iz % 4) * 0.25;
                    const auto sample = [&](int k) {
                        const auto row = [&](int j) {
                            return density[j] + u * (density[j + 85] - density[j]);
                        };
                        const double west = row(k);
                        return west + v * (row(k + 17) - west);
                    };
                    double d = sample(base);
                    for (int j = 0; j < 16; ++j) {
                        const double next = sample(base + j + 1), delta = (next - d) * 0.125;
                        for (int y = j * 8; y < j * 8 + 8; ++y, d += delta)
                            blocks[Index(ix, y, iz)] = material(ix, y, iz, d);
                        d = next;
                    }
                }
        }
    }
    BetaTerrain::BetaTerrain(int64_t seed) : BetaClimate(seed) {
        Random random(seed);
        const auto make = [&](auto& layers, int count) {
            layers.reserve(count);
            for (int i = 0; i < count; ++i)
                layers.emplace_back(random);
        };
        make(low, 16);
        make(high, 16);
        make(blend, 8);
        make(beaches, 4);
        make(soil, 4);
        make(scale, 10);
        make(depth, 16);
        make(trees, 8);
    }

    double BetaTerrain::TreeNoise(int x, int z) const {
        double sum = 0, frequency = 1;
        for (const auto& layer : trees) {
            sum += layer.Perlin(x * 0.5 * frequency, z * 0.5 * frequency) / frequency;
            frequency *= 0.5;
        }
        return sum;
    }

    void BetaTerrain::Generate(int cx, int cz, const Climate& climate, Blocks& blocks) const {
        Grid a{}, b{}, density{};
        std::array<double, 25> heights{}, roughness{};
        const int x = cx * 4, z = cz * 4;
        constexpr double step = 684.412;
        Sample(low, a, x, z, 5, 17, step, step);
        Sample(high, b, x, z, 5, 17, step, step);
        Sample(blend, density, x, z, 5, 17, step / 80, step / 160);
        Sample(scale, roughness, x, z, 5, 1, 1.121);
        Sample(depth, heights, x, z, 5, 1, 200);
        for (int i = 0; i < 25; ++i) {
            const int c = (i / 5 * 3 + 1) * 16 + i % 5 * 3 + 1;
            double arid = 1 - climate.temperature[c] * climate.rain[c];
            arid *= arid;
            double relief = std::clamp((roughness[i] + 256) / 512 * (1 - arid * arid), 0.0, 1.0);
            double h = heights[i] / 8000;
            if (h < 0)
                h *= -0.3;
            h = h * 3 - 2;
            if (h < 0) {
                h = std::max(h / 2, -1.0) / 1.4 / 2;
                relief = 0;
            } else
                h = std::min(h, 1.0) / 8;
            const double center = 8.5 + h * 17 / 4;
            for (int y = 0; y < 17; ++y) {
                const int k = i * 17 + y;
                const double slope = (y - center) * 12 / (relief + 0.5);
                const double alpha = std::clamp((density[k] / 10 + 1) / 2, 0.0, 1.0);
                double d = (a[k] + alpha * (b[k] - a[k])) / 512 - slope * (slope < 0 ? 4 : 1);
                if (y > 13) {
                    const double fade = static_cast<float>(y - 13) / 3;
                    d = d * (1 - fade) - 10 * fade;
                }
                density[k] = d;
            }
        }
        Expand(
            density,
            [&](int ix, int y, int iz, double d) {
                if (d > 0)
                    return 1;
                if (y >= 64)
                    return 0;
                return y == 63 && climate.temperature[ix * 16 + iz] < 0.5 ? 79 : 9;
            },
            blocks);
    }
    void BetaTerrain::Surface(int cx, int cz, const Climate& climate, Blocks& blocks) const {
        Plane sand{}, gravel{}, cap{};
        Sample(beaches, sand, cx * 16, cz * 16, 16, 16, 1.0 / 32, 1.0 / 32, true);
        Sample(beaches, gravel, cx * 16, cz * 16, 16, 1, 1.0 / 32);
        Sample(soil, cap, cx * 16, cz * 16, 16, 16, 1.0 / 16, 1.0 / 16, true);
        Random random(
            bedrock::WrapAdd(bedrock::WrapMul(cx, 341873128712LL), bedrock::WrapMul(cz, 132897987541LL)));
        for (int z = 0; z < 16; ++z)
            for (int x = 0; x < 16; ++x) {
                const int i = x * 16 + z;
                const bool sandy = sand[i] + random.NextDouble() * 0.2 > 0;
                const bool rocky = gravel[i] + random.NextDouble() * 0.2 > 3;
                const int layers = static_cast<int>(cap[i] / 3 + 3 + random.NextDouble() * 0.25);
                int remaining = -1;
                const bool desert = climate.biome[i] == 2;
                uint8_t top = desert ? 12 : 2, fill = desert ? 12 : 3;
                for (int y = 127; y >= 0; --y) {
                    auto& block = blocks[Index(x, y, z)];
                    if (y <= random.NextInt(5)) {
                        block = 7;
                    } else if (!block) {
                        remaining = -1;
                    } else if (block == 1) {
                        if (remaining == -1) {
                            if (layers <= 0) {
                                top = 0;
                                fill = 1;
                            } else if (y >= 60 && y <= 65) {
                                top = sandy ? 12 : rocky ? 0 : desert ? 12 : 2;
                                fill = sandy ? 12 : rocky ? 13 : desert ? 12 : 3;
                            }
                            if (y < 64 && !top)
                                top = 9;
                            remaining = layers;
                            block = y >= 63 ? top : fill;
                        } else if (remaining > 0) {
                            block = fill;
                            if (--remaining == 0 && fill == 12) {
                                remaining = random.NextInt(4);
                                fill = 24;
                            }
                        }
                    }
                }
            }
    }

    Random BetaTerrain::Nether(int cx, int cz, Blocks& blocks) const {
        Grid a{}, b{}, density{};
        constexpr double horizontal = 684.412, vertical = 2053.236;
        Sample(low, a, cx * 4, cz * 4, 5, 17, horizontal, vertical);
        Sample(high, b, cx * 4, cz * 4, 5, 17, horizontal, vertical);
        Sample(blend, density, cx * 4, cz * 4, 5, 17, horizontal / 80, vertical / 60);
        for (int y = 0; y <= 16; ++y) {
            const double edge = std::max(0, 4 - std::min(y, 16 - y));
            const double bias = 2 * std::cos(y * std::numbers::pi * 6 / 17) - 10 * edge * edge * edge;
            const double fade = std::max(0, y - 13) / 3.0f;
            for (size_t k = y; k < density.size(); k += 17) {
                const double alpha = std::clamp((density[k] / 10 + 1) / 2, 0.0, 1.0);
                const double value = (a[k] + alpha * (b[k] - a[k])) / 512 - bias;
                density[k] = value * (1 - fade) - 10 * fade;
            }
        }
        Expand(
            density,
            [](int, int y, int, double d) {
                return d > 0 ? 87 : y < 32 ? 11 : 0;
            },
            blocks);
        Plane soul{}, gravel{}, depthMap{};
        Sample(beaches, soul, cx * 16, cz * 16, 16, 16, 1. / 32, 1. / 32, true);
        Sample(beaches, gravel, cx * 16, cz * 16, 16, 1, 1. / 32);
        Sample(soil, depthMap, cx * 16, cz * 16, 16, 16, 1. / 16, 1. / 16, true);
        Random random(
            bedrock::WrapAdd(bedrock::WrapMul(cx, 341873128712LL), bedrock::WrapMul(cz, 132897987541LL)));
        for (int z = 0; z < 16; ++z)
            for (int x = 0; x < 16; ++x) {
                const int i = x * 16 + z;
                const bool sand = soul[i] + random.NextDouble() * 0.2 > 0;
                const bool stones = gravel[i] + random.NextDouble() * 0.2 > 0;
                const int thickness = int(depthMap[i] / 3 + 3 + random.NextDouble() * 0.25);
                int remaining = -1;
                uint8_t top = 87, fill = 87;
                for (int y = 127; y >= 0; --y) {
                    auto& block = blocks[Index(x, y, z)];
                    if (y >= 127 - random.NextInt(5) || y <= random.NextInt(5)) {
                        block = 7;
                    } else if (!block) {
                        remaining = -1;
                    } else if (block == 87) {
                        if (remaining == -1) {
                            if (thickness <= 0) {
                                top = y < 64 ? 11 : 0;
                                fill = 87;
                            } else if (y >= 60 && y <= 65) {
                                top = sand ? 88 : stones ? 13 : 87;
                                fill = sand ? 88 : 87;
                            }
                            remaining = thickness;
                            block = y >= 63 ? top : fill;
                        } else if (remaining > 0) {
                            --remaining;
                            block = fill;
                        }
                    }
                }
            }
        return random;
    }
}
