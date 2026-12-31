#pragma once
#include "world/level/structure/Structures.hpp"

#include <vector>

namespace perlin::server::structure {
    enum class VillageStyle { Plains, Desert, Savanna, Snowy, Taiga };
    void BuildCamp(Start& start);
    std::shared_ptr<Blueprint> ReadPiece(const WorldProbe& world, const std::string& path, bool carve = true);
    bool PlaceModel(Start& start, const std::string& path, int x, int y, int z, int turn,
                    bool mirror = false, bool carve = true);
    void BuildVillage(Start& start, VillageStyle style);
    void BuildPillagerOutpost(Start& start);
    void BuildAncientCity(Start& start);
    void BuildTrailRuins(Start& start);
    void BuildShipwreck(Start& start);
    void BuildOceanRuin(Start& start);
    void BuildRuinedPortal(Start& start);
    void BuildBuriedTreasure(Start& start);
    void BuildMineshaft(Start& start);
    void BuildMonument(Start& start);
    void BuildMansion(Start& start);
    void BuildStronghold(Start& start);
    int ScatteredHeight(const Start& start, int width, int depth, bool lowest = false);
    void BuildDesertPyramid(Start& start);
    void BuildJunglePyramid(Start& start);
    void BuildSwampHut(Start& start);
    void BuildIgloo(Start& start);
    void BuildFortress(Start& start);
    void BuildBastion(Start& start);
    void BuildNetherFossil(Start& start);

    // The start chunks of the 128 strongholds, on rings around the origin.
    std::vector<ChunkPos> StrongholdChunks(int64_t seed);
}
