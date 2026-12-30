#include "world/level/levelgen/nether/NetherNoise.hpp"

#include "world/level/levelgen/GeneratorBiomes.hpp"
#include "world/level/levelgen/bedrock/OverworldNoise.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <limits>

namespace perlin::server::nether {
    // One random stream initializes both 16-octave limit stacks and the 8-octave blend stack.
    Density::Density(int64_t seed) {
        bedrock::MersenneTwister random(static_cast<uint32_t>(seed));
        for (int i = 0; i < 16; ++i) {
            minimum.emplace_back(random);
        }
        for (int i = 0; i < 16; ++i) {
            maximum.emplace_back(random);
        }
        for (int i = 0; i < 8; ++i) {
            blend.emplace_back(random);
        }
    }

    Density::Grid Density::Corners(int cx, int cz) const {
        Grid low{}, high{}, main{};
        constexpr float horizontal = 684.412f, vertical = 2053.236f;
        float frequency = 1.0f;
        for (size_t i = 0; i < minimum.size(); ++i, frequency *= 0.5f) {
            minimum[i].Add(low, kGridWidth, kGridHeight, cx, cz, horizontal, vertical, frequency);
            maximum[i].Add(high, kGridWidth, kGridHeight, cx, cz, horizontal, vertical, frequency);
            if (i < blend.size()) {
                blend[i].Add(main, kGridWidth, kGridHeight, cx, cz, horizontal / 80.0f, vertical / 60.0f,
                             frequency);
            }
        }
        // Closes the floor and the roof with a six-period cosine profile.
        std::array<float, kGridHeight> profile{};
        for (int y = 0; y < kGridHeight; ++y) {
            float adjust = std::cos(static_cast<float>(y) * std::numbers::pi_v<float> * 6.0f / 17.0f) * 2.0f;
            const float edge = static_cast<float>(std::min(y, 16 - y));
            if (edge < 4.0f) {
                const float e = 4.0f - edge;
                adjust -= e * e * e * 10.0f;
            }
            profile[static_cast<size_t>(y)] = adjust;
        }
        for (size_t i = 0; i < low.size(); ++i) {
            const int y = static_cast<int>(i) % kGridHeight;
            const float mix = std::clamp((main[i] / 10.0f + 1.0f) * 0.5f, 0.0f, 1.0f);
            float d = bedrock::Lerp(mix, low[i] / 512.0f, high[i] / 512.0f);
            d -= profile[static_cast<size_t>(y)];
            if (y > 13) {
                d = bedrock::Lerp(static_cast<float>(y - 13) / 3.0f, d, -10.0f);
            }
            low[i] = d;
        }
        return low;
    }

    void Density::Fill(int cx, int cz, std::span<float, 16 * 16 * kHeight> out) const {
        const Grid grid = Corners(cx, cz);
        const auto at = [&](int x, int z, int y) {
            return grid[static_cast<size_t>((x * kGridWidth + z) * kGridHeight + y)];
        };
        for (int x = 0; x < 16; ++x) {
            for (int z = 0; z < 16; ++z) {
                const int a = x / 4, b = z / 4;
                const float dx = static_cast<float>(x % 4) / 4.0f, dz = static_cast<float>(z % 4) / 4.0f;
                const auto plane = [&](int t) {
                    return bedrock::Lerp(dz, bedrock::Lerp(dx, at(a, b, t), at(a + 1, b, t)),
                                         bedrock::Lerp(dx, at(a, b + 1, t), at(a + 1, b + 1, t)));
                };
                float below = plane(0);
                for (int cell = 0; cell < kGridHeight - 1; ++cell) {
                    const float above = plane(cell + 1);
                    for (int y = 0; y < 8; ++y) {
                        out[static_cast<size_t>((x * 16 + z) * kHeight + cell * 8 + y)] =
                            bedrock::Lerp(static_cast<float>(y) / 8.0f, below, above);
                    }
                    below = above;
                }
            }
        }
    }

    namespace {
        constexpr uint64_t mixLayer(uint64_t state, uint64_t value) {
            return state * (state * 0x5851f42d4c957f2dULL + 0x14057b7ef767814fULL) + value;
        }
    }

    Climate::Climate(int64_t seed) : zoomSeed(static_cast<uint64_t>(seed)) {
        for (int pass = 0; pass < 3; ++pass)
            zoomSeed = mixLayer(zoomSeed, 0x86bab6d7626f4bd8ULL);
        for (size_t i = 0; i < fields.size(); ++i) {
            bedrock::MersenneTwister random(static_cast<uint32_t>(seed) + static_cast<uint32_t>(i));
            for (int octave = 0; octave < 4; ++octave)
                fields[i].emplace_back(random);
        }
    }

    Biome Climate::Pick(int x, int z) const {
        const auto sample = [&](const auto& octaves) {
            auto pair = [&](int offset, float scale) {
                const float u = x * scale / 64.f, v = z * scale / 64.f;
                const float high = octaves[offset].Sample(u, 0, v);
                const float low = octaves[offset + 1].Sample(u * .5f, 0, v * .5f);
                return (high + 2.f * low) * (1.f / 3.f);
            };
            return (pair(0, 1.f) + pair(2, 1.0181268f)) * 1.25f;
        };
        const float temperature = sample(fields[0]), humidity = sample(fields[1]);
        // Altitude and weirdness have identical targets for all five vanilla biomes.
        struct Site {
            float temperature, humidity, offset;
            Biome biome;
        };
        static constexpr Site sites[] = {{0, 0, 0, Biome::Wastes},
                                         {.4f, 0, 0, Biome::CrimsonForest},
                                         {0, -.5f, 0, Biome::SoulSandValley},
                                         {-.5f, 0, .175f, Biome::BasaltDeltas},
                                         {0, .5f, .375f, Biome::WarpedForest}};
        float best = std::numeric_limits<float>::max();
        Biome chosen = Biome::Wastes;
        for (const auto& site : sites) {
            const float dt = temperature - site.temperature, dh = humidity - site.humidity;
            const float distance = dt * dt + dh * dh + site.offset * site.offset;
            if (distance < best) {
                best = distance;
                chosen = site.biome;
            }
        }
        return chosen;
    }

    Climate::Corner Climate::Point(int qx, int qz) const {
        uint64_t state = zoomSeed;
        for (int i = 0; i < 2; ++i) {
            state = mixLayer(state, int64_t(qx) * 4);
            state = mixLayer(state, int64_t(qz) * 4);
        }
        auto jitter = [](uint64_t word) {
            return (float((word >> 24) & 1023) / 1024.f - .5f) * 3.6f;
        };
        return {jitter(state), jitter(mixLayer(state, zoomSeed)), Pick(qx, qz)};
    }

    Biome Climate::Nearest(int x, int z, const Corner* first, int stride) {
        float best = 1000.f;
        const Corner* winner = nullptr;
        for (int i = 0; i < 4; ++i) {
            const int dx = i & 1, dz = i >> 1;
            const auto& point = first[dx * stride + dz];
            const float a = point.x + 4 * dx - x, b = point.z + 4 * dz - z;
            const float d = a * a + b * b;
            if (d < best) {
                winner = &point;
                best = d;
            } else if (d == best) {
                winner = nullptr;
            }
        }
        return winner ? winner->biome : first[stride + 1].biome;
    }

    BiomeGrid Climate::Biomes(int chunkX, int chunkZ) const {
        // The two-block offset requires one extra climate point on each edge.
        std::array<Corner, 36> sites;
        for (int i = 0; i < 36; ++i)
            sites[i] = Point(chunkX * 4 + i / 6 - 1, chunkZ * 4 + i % 6 - 1);
        BiomeGrid grid;
        for (int x = 0; x < 16; ++x)
            for (int z = 0; z < 16; ++z) {
                const int i = (x + 2) / 4 * 6 + (z + 2) / 4;
                grid.columns[x * 16 + z] = Nearest((x + 2) % 4, (z + 2) % 4, sites.data() + i, 6);
            }
        return grid;
    }

    Biome Climate::AtBlock(int x, int z) const {
        const int qx = (x - 2) >> 2, qz = (z - 2) >> 2;
        const std::array<Corner, 4> sites{Point(qx, qz), Point(qx, qz + 1),
                                          Point(qx + 1, qz), Point(qx + 1, qz + 1)};
        return Nearest((x - 2) & 3, (z - 2) & 3, sites.data(), 2);
    }

    int TableIndex(Biome biome) {
        static const std::array<int, 5> indices = {
            GeneratorBiomeIndex("nether_wastes"), GeneratorBiomeIndex("soul_sand_valley"),
            GeneratorBiomeIndex("crimson_forest"), GeneratorBiomeIndex("warped_forest"),
            GeneratorBiomeIndex("basalt_deltas")};
        return indices[static_cast<size_t>(biome)];
    }
}
