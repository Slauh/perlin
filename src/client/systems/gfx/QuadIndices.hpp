#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace perlin {
    inline constexpr uint32_t kVerticesPerQuad = 4;
    inline constexpr uint32_t kIndicesPerQuad = 6;

    // Canonical winding used by terrain and ordinary (single-sided) model quads.
    // Supports mapped GPU staging memory without alignment assumptions.
    inline void WriteQuadSuffix(void* dst, uint32_t firstQuad, uint32_t endQuad) {
        auto* bytes = static_cast<uint8_t*>(dst);
        // Two quads fill three complete 128-bit stores, even at unaligned
        // staging offsets. Keep an odd trailing quad within the mapped range.
        uint32_t quad = firstQuad;
        for (; quad < endQuad && endQuad - quad >= 2; quad += 2) {
            const uint32_t base = quad * kVerticesPerQuad;
            constexpr uint32_t pattern[] = {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7};
            uint32_t pair[2 * kIndicesPerQuad];
            for (size_t i = 0; i < 2 * kIndicesPerQuad; ++i)
                pair[i] = base + pattern[i];
            std::memcpy(bytes + size_t(quad - firstQuad) * kIndicesPerQuad * sizeof(uint32_t), pair,
                        sizeof(pair));
        }
        if (quad < endQuad) {
            const uint32_t baseVertex = quad * kVerticesPerQuad;
            const uint32_t indices[kIndicesPerQuad] = {baseVertex, baseVertex + 1, baseVertex + 2,
                                                       baseVertex, baseVertex + 2, baseVertex + 3};
            std::memcpy(bytes + size_t(quad - firstQuad) * sizeof(indices), indices, sizeof(indices));
        }
    }

    inline void WriteQuadIndices(void* dst, uint32_t firstQuad, uint32_t endQuad) {
        if (firstQuad < endQuad)
            WriteQuadSuffix(static_cast<uint8_t*>(dst) +
                                size_t(firstQuad) * kIndicesPerQuad * sizeof(uint32_t),
                            firstQuad, endQuad);
    }

    // Fallback callers request whole quads. Preserve the existing prefix when growing.
    inline void GrowQuadIndices(std::vector<uint32_t>& indices, uint32_t indexCount) {
        if (indices.size() >= indexCount)
            return;
        const uint32_t existingQuads = static_cast<uint32_t>(indices.size() / kIndicesPerQuad);
        constexpr uint32_t maxQuads = UINT32_MAX / kIndicesPerQuad;
        const uint32_t targetQuads =
            std::max(indexCount / kIndicesPerQuad, std::min(maxQuads, existingQuads * 2));
        indices.resize(size_t(targetQuads) * kIndicesPerQuad);
        WriteQuadIndices(indices.data(), existingQuads, targetQuads);
    }
}
