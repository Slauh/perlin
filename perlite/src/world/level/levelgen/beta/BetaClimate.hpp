#pragma once
#include "../bedrock/Random.hpp"
#include <numeric>
#include <vector>

namespace perlin::server::beta {
    using Random = bedrock::LegacyRandom;
    using Plane = std::array<double, 256>;
    enum class Habitat { Forest, Seasonal, Rainforest, Taiga, Desert, Plains, Tundra, Other };

    struct Climate {
        Plane temperature, rain;
        std::array<uint8_t, 256> biome;
    };

    struct Noise {
        explicit Noise(Random& random);
        double Perlin(double x, double y) const;
        double Simplex(double x, double z) const;
        void Add(double* out, int size, int height, int x, int z, double horizontal, double vertical,
                 double frequency, bool surface) const;
        double ox, oy, oz;
        std::array<uint8_t, 512> p;
    };

    inline double Gradient(int hash, double x, double y, double z) {
        // Each hash selects two signed axes. A lookup avoids branching
        // on the permutation for every corner of every octave.
        static constexpr auto directions = [] {
            std::array<std::array<double, 3>, 16> axes{};
            for (int h = 0; h < 16; ++h) {
                axes[h][h < 8 ? 0 : 1] = h & 1 ? -1 : 1;
                axes[h][h < 4 ? 1 : h == 12 || h == 14 ? 0 : 2] = h & 2 ? -1 : 1;
            }
            return axes;
        }();
        const auto& d = directions[hash & 15];
        return d[0] * x + d[1] * y + d[2] * z;
    }
    inline Noise::Noise(Random& random)
        : ox(random.NextDouble() * 256), oy(random.NextDouble() * 256), oz(random.NextDouble() * 256) {
        std::iota(p.begin(), p.begin() + 256, 0);
        for (int i = 0; i < 256; ++i) {
            std::swap(p[i], p[i + random.NextInt(256 - i)]);
            p[i + 256] = p[i];
        }
    }

    inline double Noise::Simplex(double x, double z) const {
        constexpr double skew = 0.3660254037844386, unskew = 0.21132486540518713;
        x += ox;
        z += oy;
        const double s = (x + z) * skew;
        const int i = static_cast<int>(std::floor(x + s)), j = static_cast<int>(std::floor(z + s));
        const double t = (i + j) * unskew;
        x -= i - t;
        z -= j - t;
        const auto corner = [&](int dx, int dz) {
            const double a = x - dx + (dx + dz) * unskew, b = z - dz + (dx + dz) * unskew;
            const double weight = 0.5 - a * a - b * b;
            if (weight <= 0)
                return 0.0;
            const int h = p[(i & 255) + dx + p[(j & 255) + dz]] % 12;
            const double square = weight * weight;
            return square * square * Gradient(h, a, b, 0);
        };
        return 70 * (corner(0, 0) + corner(x > z, x <= z) + corner(1, 1));
    }


    // Protocol 14 transmits a world seed instead of biome bytes.
    class BetaClimate {
        std::vector<Noise> heat, wet, variation;
        static double ClimateAt(const std::vector<Noise>& layers, int x, int z, double scale, double persistence) {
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
        static uint8_t Biome(double t, double r) {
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
    public:
        struct SamplePoint {
            double temperature, rain;
            uint8_t biome;

            Habitat Vegetation() const {
                // Seasonal forest and shrubland share network biome IDs with forest and plains.
                const float t = int(temperature * 63) / 63.0f;
                switch (biome) {
                case 4: return t < 0.97f ? Habitat::Forest : Habitat::Seasonal;
                case 1: return t < 0.97f ? Habitat::Other : Habitat::Plains;
                case 2: return Habitat::Desert;
                case 5: return Habitat::Taiga;
                case 12: return Habitat::Tundra;
                case 21: return Habitat::Rainforest;
                default: return Habitat::Other;
                }
            }
        };
        SamplePoint ClimateAtPoint(int x, int z) const;
        Climate Weather(int x, int z) const;
        explicit BetaClimate(int64_t seed) {
            const auto make = [](auto& layers, int count, int64_t source) {
                Random random(source);
                layers.reserve(count);
                for (int i = 0; i < count; ++i)
                    layers.emplace_back(random);
            };
            make(heat, 4, bedrock::WrapMul(seed, 9871));
            make(wet, 4, bedrock::WrapMul(seed, 39811));
            make(variation, 2, bedrock::WrapMul(seed, 543321));
        }
    };

    inline BetaClimate::SamplePoint BetaClimate::ClimateAtPoint(int a, int b) const {
        const double delta = ClimateAt(variation, a, b, 0.25, 1 / 1.7) * 1.1 + 0.5;
        const double temp = (ClimateAt(heat, a, b, 0.025f, 0.25) * 0.15 + 0.7) * 0.99 + delta * 0.01;
        const double rain = (ClimateAt(wet, a, b, 0.05f, 1.0 / 3) * 0.15 + 0.5) * 0.998 + delta * 0.002;
        const double t = std::clamp(1 - (1 - temp) * (1 - temp), 0.0, 1.0);
        const double r = std::clamp(rain, 0.0, 1.0);
        return {t, r, Biome(static_cast<int>(t * 63) / 63.0f, static_cast<int>(r * 63) / 63.0f)};
    }

    inline Climate BetaClimate::Weather(int x, int z) const {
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

}
