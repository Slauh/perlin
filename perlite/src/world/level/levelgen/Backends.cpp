#include "world/level/levelgen/beta/BetaNether.hpp"
#include "world/level/levelgen/Generator.hpp"
#include "world/level/levelgen/bedrock/Overworld.hpp"
#include "world/level/levelgen/beta/BetaBackend.hpp"
#include "world/level/levelgen/end/EndBackend.hpp"
#include "world/level/levelgen/nether/NetherBackend.hpp"

namespace perlin::server {
    std::unique_ptr<TerrainBackend> CreateTerrainBackend(const ServerConfig& config, int dimension) {
        if (dimension == kNether) {
            if (config.Beta())
                return std::make_unique<beta::BetaNether>(static_cast<int64_t>(config.seed));
            return std::make_unique<nether::NetherBackend>(config);
        }
        if (dimension == kEnd) {
            return std::make_unique<theend::EndBackend>(config);
        }
        const auto* profile = worldgen::FindGenerator(config.generator);
        if (!profile)
            return nullptr;
        if (config.Flat())
            return std::make_unique<FlatCpuBackend>(config);
        switch (profile->terrain) {
        case worldgen::TerrainKind::Beta173:
            return std::make_unique<beta::BetaBackend>(static_cast<int64_t>(config.seed));
        case worldgen::TerrainKind::Java:
        case worldgen::TerrainKind::Bedrock:
            return std::make_unique<bedrock::OverworldBackend>(config);
        }
        return nullptr;
    }
}
