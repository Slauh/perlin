#pragma once
#include "world/level/structure/Structures.hpp"

namespace perlin::server::structure {
    struct Joint {
        int x, y, z, facing;
        std::string name, target, pool;
    };

    struct Brick {
        int x, y, z;
        bool chiseled;
    };

    std::shared_ptr<Blueprint> ConnectedModel(const WorldProbe&, const std::string&, bool,
                                              std::vector<Joint>* joints,
                                              std::vector<Brick>* bricks = nullptr);
    bool AssembleBastion(Start& start);
}
