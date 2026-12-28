#pragma once
#include "BetaClimate.hpp"
#include <array>
#include <vector>
#include <numbers>

namespace perlin::server::beta {
    using Blocks = std::array<uint8_t, 16 * 16 * 128>;
    void Carve(int64_t seed, int cx, int cz, Blocks& blocks, bool nether = false);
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

    class BetaTerrain : public BetaClimate {
    public:
        explicit BetaTerrain(int64_t seed);
        Random Nether(int cx, int cz, Blocks& blocks) const;
        double TreeNoise(int x, int z) const;
        void Generate(int cx, int cz, const Climate& climate, Blocks& blocks) const;
        void Surface(int cx, int cz, const Climate& climate, Blocks& blocks) const;

    private:
        std::vector<Noise> low, high, blend, beaches, soil, scale, depth, trees;
    };
}
