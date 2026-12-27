#pragma once

#include <bit>
#include <cstdint>

namespace perlin {
    // Positive support vertex only. This is the exact outside test used by
    // Frustum::Test, without also calculating full containment.
    inline bool FrustumVisible(const float (&planes)[6][4], float x0, float y0, float z0, float x1, float y1,
                               float z1) {
        for (const auto& p : planes) {
            const float maxDistance = p[0] * (p[0] >= 0 ? x1 : x0) + p[1] * (p[1] >= 0 ? y1 : y0) +
                                      p[2] * (p[2] >= 0 ? z1 : z0) + p[3];
            if (maxDistance < 0.0f)
                return false;
        }
        return true;
    }

    inline constexpr uint8_t kAllFrustumPlanes = 0x3f;
    inline constexpr uint8_t kFrustumOutside = 0x80;

    // A parent AABB that intersects the frustum only needs to test its
    // contained children against planes the parent did not fully pass.
    // Zero means Inside, 0x80 means Outside, other bits are active planes.
    template <unsigned First>
    inline uint8_t FrustumMaskFrom(const float (&planes)[6][4], float x0, float y0, float z0, float x1,
                                   float y1, float z1, unsigned active, unsigned unknown) {
        for (unsigned i = First; i < 6; ++i) {
            const auto& p = planes[i];
            const float maxDistance = p[0] * (p[0] >= 0 ? x1 : x0) + p[1] * (p[1] >= 0 ? y1 : y0) +
                                      p[2] * (p[2] >= 0 ? z1 : z0) + p[3];
            if (maxDistance < 0.0f)
                return kFrustumOutside;
            const float minDistance = p[0] * (p[0] >= 0 ? x0 : x1) + p[1] * (p[1] >= 0 ? y0 : y1) +
                                      p[2] * (p[2] >= 0 ? z0 : z1) + p[3];
            if (minDistance < 0.0f)
                active |= 1u << i;
            else if (!(minDistance >= 0.0f))
                unknown |= 1u << i;
        }
        // Preserve the old full-containment classification for NaNs; if the
        // parent intersects, conservatively retain unordered planes as well.
        return static_cast<uint8_t>(active ? active | unknown : 0u);
    }

    inline uint8_t FrustumPlaneMask(const float (&planes)[6][4], float x0, float y0, float z0, float x1,
                                    float y1, float z1) {
        return FrustumMaskFrom<0>(planes, x0, y0, z0, x1, y1, z1, 0, 0);
    }

    // Each lane represents a side plane. Reuse the transposed coefficients
    // while scanning columns, and test the depth planes only for survivors.
    class FrustumMaskBatch {
        const float (&planes)[6][4];
#if (defined(__clang__) || defined(__GNUC__)) && (defined(__SSE2__) || defined(__ARM_NEON))
        using Floats = float __attribute__((vector_size(16)));
        using Ints = int __attribute__((vector_size(16)));
        Floats x, y, z, w;

        static unsigned Bits(Ints mask) {
            const auto bits = mask & Ints{1, 2, 4, 8};
            return bits[0] | bits[1] | bits[2] | bits[3];
        }

    public:
        explicit FrustumMaskBatch(const float (&p)[6][4]) : planes(p) {
            for (unsigned i = 0; i < 4; ++i) {
                x[i] = p[i][0];
                y[i] = p[i][1];
                z[i] = p[i][2];
                w[i] = p[i][3];
            }
        }

        [[gnu::always_inline]] uint8_t Mask(float x0, float y0, float z0, float x1, float y1,
                                            float z1) const {
            const Floats outer =
                x * (x >= 0.f ? x1 : x0) + y * (y >= 0.f ? y1 : y0) + z * (z >= 0.f ? z1 : z0) + w;
            if (Bits(outer < 0.f))
                return kFrustumOutside;
            const Floats inner =
                x * (x >= 0.f ? x0 : x1) + y * (y >= 0.f ? y0 : y1) + z * (z >= 0.f ? z0 : z1) + w;
            return FrustumMaskFrom<4>(planes, x0, y0, z0, x1, y1, z1, Bits(inner < 0.f),
                                      Bits(~(inner >= 0.f)));
        }
#else
    public:
        explicit FrustumMaskBatch(const float (&p)[6][4]) : planes(p) {}

        uint8_t Mask(float x0, float y0, float z0, float x1, float y1, float z1) const {
            return FrustumPlaneMask(planes, x0, y0, z0, x1, y1, z1);
        }
#endif
    };

    inline bool FrustumVisibleMasked(const float (&planes)[6][4], unsigned active, float x0, float y0,
                                     float z0, float x1, float y1, float z1) {
        if (active == kAllFrustumPlanes)
            return FrustumVisible(planes, x0, y0, z0, x1, y1, z1);
        while (active) {
            const auto& p = planes[std::countr_zero(active)];
            const float maxDistance = p[0] * (p[0] >= 0 ? x1 : x0) + p[1] * (p[1] >= 0 ? y1 : y0) +
                                      p[2] * (p[2] >= 0 ? z1 : z0) + p[3];
            if (maxDistance < 0.0f)
                return false;
            active &= active - 1;
        }
        return true;
    }

    // Section bounds span a full 16 blocks and may extend beyond the actual
    // vertex bounds of the chunk. Only skip planes for genuinely nested boxes.
    inline bool FrustumSectionVisible(const float (&planes)[6][4], unsigned active, float x0, float parentLo,
                                      float parentHi, float z0, float y0, float y1, float x1, float z1) {
        if (!active)
            return true;
        if (!(y0 >= parentLo && y1 <= parentHi))
            active = kAllFrustumPlanes;
        return FrustumVisibleMasked(planes, active, x0, y0, z0, x1, y1, z1);
    }
}
