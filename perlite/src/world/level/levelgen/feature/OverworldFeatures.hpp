#pragma once
#include "world/level/chunk/Chunk.hpp"
#include "world/level/levelgen/ChunkCache.hpp"
#include "world/level/levelgen/feature/Features.hpp"

#include <array>
#include <bitset>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace perlin::server::bedrock {
    // Ores, trees and plants of the Overworld, placed by rules in a fixed order.
    class OverworldFeatures {
    public:
        explicit OverworldFeatures(int64_t seed, bool java = false);
        // `region` holds the undecorated chunks around (see Generator.hpp).
        void Decorate(ChunkPos pos, const ChunkColumn* const region[], ChunkColumn& out) const;

        struct Rule {
            uint32_t salt;
            std::bitset<256> biomes;
            int count;
            double chance;
            // Heights to pick from, or the surface.
            std::optional<std::pair<int, int>> heights;
            Feature feature;
            enum class Draw {
                Default,
                Uniform,
                Triangle,
                Terrain,     // on the terrain, below what other features put there
                Corner,      // once, at the corner of the chunk
                ChunkCorner, // the same between two heights
                KelpNoise,
                BambooNoise,
                SeagrassPatch,
                GrassPatch,
                DoubleGrass,
                PlainsFlowers,
                Pumpkin
            };
            Draw draw = Draw::Default;
            int denominator = 1;
        };
        const std::vector<Rule>& Rules() const {
            return rules;
        }

    private:
        SourceBlocks BlocksOf(ChunkPos source, ChunkPos center, const ChunkColumn* const region[],
                              RawSurface& surface) const;

        std::optional<int64_t> javaSeed;
        uint32_t seed;
        std::pair<uint32_t, uint32_t> multipliers;
        std::vector<Rule> rules;
        std::array<size_t, 4> passEnds{}; // first, underground, surface, flowers
        mutable ChunkCache<SourceBlocks> sources{1024};
    };
}
