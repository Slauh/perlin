#pragma once
#include "world/level/levelgen/bedrock/Random.hpp"
#include <array>
#include <vector>
#include <numbers>

namespace perlin::server::beta {
    using Random = bedrock::LegacyRandom;
    using Blocks = std::array<uint8_t, 16 * 16 * 128>;
    void Carve(int64_t seed, int cx, int cz, Blocks& blocks);
    using Plane = std::array<double, 256>;
    constexpr int Index(int x, int y, int z) {
        return (x * 16 + z) * 128 + y;
    }

    inline float Trig(float angle, bool cosine = false) {
        static const auto table = [] {
            std::array<float, 65536> values{};
            for (size_t i = 0; i < values.size(); ++i)
                values[i] = static_cast<float>(std::sin(i * std::numbers::pi / 32768));
            return values;
        }();
        return table[static_cast<int>(angle * 10430.378f + (cosine ? 16384.0f : 0.0f)) & 65535];
    }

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

    class BetaTerrain {
    public:
        explicit BetaTerrain(int64_t seed);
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
        double TreeNoise(int x, int z) const;
        Climate Weather(int x, int z) const;
        void Generate(int cx, int cz, const Climate& climate, Blocks& blocks) const;
        void Surface(int cx, int cz, const Climate& climate, Blocks& blocks) const;

    private:
        std::vector<Noise> low, high, blend, beaches, soil, scale, depth, trees, heat, wet, variation;
    };
}
