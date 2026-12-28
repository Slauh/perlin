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
        double ClimateAt(const std::vector<Noise>& layers, int x, int z, double scale, double persistence) {
            double value = 0, amplitude = 0.55;
            scale /= 1.5;
            for (const auto& layer : layers) {
                value += layer.Simplex(x * scale, z * scale) * amplitude;
                scale *= persistence;
                amplitude *= 2;
            }
            return value;
        }
        // Map the old climate table to the nearest network biome identifiers.
        uint8_t Biome(double t, double r) {
            r *= t;
            if (t < 0.1)
                return 12;
            if (r < 0.2)
                return t < 0.5 ? 12 : t < 0.95 ? 35 : 2;
            if (r > 0.5 && t < 0.7)
                return 6;
            if (t < 0.5)
                return 5;
            if (t < 0.97)
                return r < 0.35 ? 1 : 4;
            return r < 0.45 ? 1 : r < 0.9 ? 4 : 21;
        }
    }
    BetaTerrain::BetaTerrain(int64_t seed) {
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
        random = Random(bedrock::WrapMul(seed, 9871));
        make(heat, 4);
        random = Random(bedrock::WrapMul(seed, 39811));
        make(wet, 4);
        random = Random(bedrock::WrapMul(seed, 543321));
        make(variation, 2);
    }

    BetaTerrain::SamplePoint BetaTerrain::ClimateAtPoint(int a, int b) const {
        const double delta = ClimateAt(variation, a, b, 0.25, 1 / 1.7) * 1.1 + 0.5;
        const double temp = (ClimateAt(heat, a, b, 0.025f, 0.25) * 0.15 + 0.7) * 0.99 + delta * 0.01;
        const double rain = (ClimateAt(wet, a, b, 0.05f, 1.0 / 3) * 0.15 + 0.5) * 0.998 + delta * 0.002;
        const double t = std::clamp(1 - (1 - temp) * (1 - temp), 0.0, 1.0);
        const double r = std::clamp(rain, 0.0, 1.0);
        return {t, r, Biome(static_cast<int>(t * 63) / 63.0f, static_cast<int>(r * 63) / 63.0f)};
    }

    double BetaTerrain::TreeNoise(int x, int z) const {
        double sum = 0, frequency = 1;
        for (const auto& layer : trees) {
            sum += layer.Perlin(x * 0.5 * frequency, z * 0.5 * frequency) / frequency;
            frequency *= 0.5;
        }
        return sum;
    }

    Climate BetaTerrain::Weather(int x, int z) const {
        Climate result;
        for (int i = 0; i < 256; ++i) {
            const int a = x + i / 16, b = z + i % 16;
            const auto point = ClimateAtPoint(a, b);
            result.temperature[i] = point.temperature;
            result.rain[i] = point.rain;
            result.biome[i] = point.biome;
        }
        return result;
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
                        blocks[Index(ix, y, iz)] = d > 0                                                ? 1
                                                   : y >= 64                                            ? 0
                                                   : y == 63 && climate.temperature[ix * 16 + iz] < 0.5 ? 79
                                                                                                        : 9;
                    d = next;
                }
            }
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
}
