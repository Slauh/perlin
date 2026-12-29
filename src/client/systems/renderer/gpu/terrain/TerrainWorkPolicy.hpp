#pragma once
#include <cstdint>
#include <algorithm>

namespace perlin::gpu {
    inline constexpr uint32_t kOptNearFirst = 16u;

    // The pyramid touches roughly one third as many texels as the depth target.
    // Use a lower starting threshold on discrete GPUs. A timing trial can
    // overturn either choice there. Hysteresis avoids oscillating as a few
    // chunks stream in or out near the threshold.
    inline bool TerrainOcclusionWorthwhile(bool unified, bool active, uint64_t candidateIndices,
                                           uint32_t width, uint32_t height) noexcept {
        if (width < 8 || height < 8 || !candidateIndices)
            return false;
        const uint64_t pixels = uint64_t{width} * height;
        const uint64_t threshold =
            unified ? std::max<uint64_t>(240000, pixels / 3) : std::max<uint64_t>(120000, pixels / 8);
        return candidateIndices >= (active ? threshold * 3 / 4 : threshold);
    }
}
