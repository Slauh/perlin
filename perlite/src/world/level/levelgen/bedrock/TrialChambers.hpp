#pragma once
#include "world/level/chunk/Chunk.hpp"
#include <functional>
#include <memory>
#include <string>
namespace perlin::server::bedrock {
    class TrialChambers {
    public:
        TrialChambers(int64_t seed, std::string dir);
        bool Locate(int x, int z, int radius, int& outX, int& outZ,
                    const std::function<int(int, int, int)>& biome) const;
        void Place(ChunkPos pos, ChunkColumn& out, const std::function<int(int, int, int)>& biome) const;

    private:
        struct Data;
        std::shared_ptr<Data> data;
    };
}
