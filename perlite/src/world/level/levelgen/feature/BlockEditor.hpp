#pragma once
#include "world/level/levelgen/bedrock/BlockTraits.hpp"

namespace perlin::server::bedrock {
    // Blocks that a feature may change: generated terrain or a loaded world.
    class BlockEditor : public BlockView {
    public:
        virtual void Set(const IVec3& pos, BlockId block) = 0;
        virtual bool Reaches(int y) const = 0;
    };
}
