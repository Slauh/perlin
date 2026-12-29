#pragma once
#include "world/level/levelgen/ChunkCache.hpp"
#include "world/level/levelgen/end/EndDensity.hpp"
#include "world/level/chunk/Chunk.hpp"
#include <string_view>
#include <string>

namespace perlin::server::theend {
    struct CityPoint {
        int x, y, z;
        CityPoint Rotate(int turn) const;
        CityPoint operator+(CityPoint b) const {
            return {x + b.x, y + b.y, z + b.z};
        }
        bool operator==(const CityPoint&) const = default;
    };
    struct CityPiece {
        std::string_view name;
        CityPoint pos, size, low, high;
        int rotation;
        bool overwrite;
        uint32_t branch = 0;
        bool Intersects(const CityPiece&) const;
    };
    struct CityTemplate;
    using City = std::vector<CityPiece>;
    City PlanCity(int64_t seed, int cx, int cz, int y);
    ChunkPos CityCandidate(int64_t seed, int rx, int rz);
    class EndCities {
    public:
        EndCities(int64_t seed, const Density& density, std::string dataDir = {})
            : seed(seed), density(density), dataDir(std::move(dataDir)) {}
        bool Locate(int x, int z, int radius, int& foundX, int& foundZ) const;
        void Place(ChunkPos pos, ChunkColumn& column) const;
        std::shared_ptr<const City> At(ChunkPos start) const;

    private:
        int64_t seed;
        const Density& density;
        std::string dataDir;
        mutable ChunkCache<CityTemplate> templates{256};
        mutable ChunkCache<City> cache{512};
    };
}
