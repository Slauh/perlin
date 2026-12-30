#include "world/level/levelgen/nether/NetherBackend.hpp"
#include "world/level/levelgen/nether/NetherCarver.hpp"

#include "world/level/block/BlockCatalog.hpp"
#include "world/level/levelgen/GeneratorBiomes.hpp"
#include "world/level/levelgen/Columns.hpp"
#include "world/level/levelgen/nether/NetherFeatures.hpp"

namespace perlin::server::nether {
    NetherBackend::NetherBackend(const ServerConfig& config)
        : seed(static_cast<int64_t>(config.seed)), density(seed), climate(seed), surface(seed),
          netherrack(BlockCatalog::Instance().DefaultBlock("netherrack")),
          lava(BlockCatalog::Instance().DefaultBlock("lava")) {
        terrain = [this, cache = std::make_shared<ChunkCache<ChunkColumn>>(192)](int cx, int cz) {
            return cache->Get(cx, cz, [&] {
                ChunkColumn raw;
                const ChunkPos pos{cx, cz};
                Generate({&pos, 1}, {&raw, 1});
                return raw;
            });
        };
        if (!config.generateStructures) {
            return;
        }
        structure::WorldProbe probe;
        probe.seed = seed;
        probe.bedrockProfile = config.generator != "java";
        probe.dataDir = config.dataDir;
        probe.dimension = kNether;
        probe.minY = 0;
        probe.maxY = kHeight - 1;
        probe.surface = [](int, int) {
            return 64;
        };
        probe.ground = probe.surface;
        probe.biome = [this](int x, int, int z) {
            return BiomeAt(x, z);
        };
        probe.terrain = terrain;
        structures = std::make_unique<structure::StructureGenerator>(std::move(probe));
    }

    void NetherBackend::Generate(std::span<const ChunkPos> positions, std::span<ChunkColumn> out) {
        std::vector<float> densities(16 * 16 * kHeight);
        std::vector<uint16_t> blocks(densities.size());
        for (size_t n = 0; n < positions.size() && n < out.size(); ++n) {
            const auto [cx, cz] = positions[n];
            density.Fill(cx, cz, std::span<float, 16 * 16 * kHeight>(densities));
            for (size_t i = 0; i < blocks.size(); ++i) {
                blocks[i] = densities[i] > 0.0f                         ? netherrack
                            : static_cast<int>(i) % kHeight < kSeaLevel ? lava
                                                                        : BlockRegistry::kAir;
            }
            const BiomeGrid biomes = climate.Biomes(cx, cz);
            surface.Build(cx, cz, biomes, blocks);
            CarveCaves(static_cast<uint32_t>(seed), cx, cz, blocks);
            StoreColumns(blocks, kHeight, out[n]);

            std::array<uint8_t, kCells> ids;
            for (int x = 0; x < 16; ++x) {
                for (int z = 0; z < 16; ++z) {
                    const int index = TableIndex(biomes.At(x, z));
                    const uint8_t id = kGeneratorBiomes[static_cast<size_t>(index)].id;
                    out[n].SetBiome(x, z, static_cast<uint8_t>(index), id);
                    ids[static_cast<size_t>(CellIndex(x, 0, z))] = id;
                }
            }
            for (int y = 1; y < 16; ++y) {
                std::copy_n(ids.begin(), 256, ids.begin() + y * 256);
            }
            for (int section = 0; section < kSections; ++section) {
                out[n].SetBlockBiomes(section, ids.data());
            }
        }
    }

    void NetherBackend::Decorate(ChunkPos pos, const ChunkColumn* const region[], ChunkColumn& out) const {
        if (structures) {
            structures->Place(pos.x, pos.z, out);
        }
        DecorateNether(seed, pos.x, pos.z, region, scattered, out, terrain);
    }

    bool NetherBackend::LocateBiome(int biome, int fromX, int fromZ, int radius,
                                    const std::atomic<bool>& cancel, int& x, int& y, int& z) {
        if (biome < 0 || biome >= static_cast<int>(kGeneratorBiomes.size()))
            return false;
        const auto id = kGeneratorBiomes[static_cast<size_t>(biome)].id;
        if (id != 8 && (id < 178 || id > 181))
            return false;
        const auto found = SearchRings(fromX, fromZ, radius, 16, cancel, [&](int px, int pz) {
            return BiomeAt(px, pz) == biome;
        });
        if (!found) {
            return false;
        }
        x = found->first;
        y = 64;
        z = found->second;
        return true;
    }

    bool NetherBackend::LocateStructure(const std::string& type, int fromX, int fromZ, int radius, int& x,
                                        int& z, bool& available) {
        available = structures && structures->Supports(type);
        return available && structures->Locate(type, fromX, fromZ, radius, x, z);
    }
}
