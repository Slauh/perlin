#pragma once

#include <bit>
#include <cstdint>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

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
#if defined(__SSE2__) || defined(_M_X64)
        __m128 x, y, z, w, positiveX, positiveY, positiveZ;

    public:
        explicit FrustumMaskBatch(const float (&p)[6][4]) : planes(p) {
            x = _mm_loadu_ps(p[0]);
            y = _mm_loadu_ps(p[1]);
            z = _mm_loadu_ps(p[2]);
            w = _mm_loadu_ps(p[3]);
            _MM_TRANSPOSE4_PS(x, y, z, w);
            positiveX = _mm_cmple_ps(_mm_setzero_ps(), x);
            positiveY = _mm_cmple_ps(_mm_setzero_ps(), y);
            positiveZ = _mm_cmple_ps(_mm_setzero_ps(), z);
        }

        uint8_t Mask(float x0, float y0, float z0, float x1, float y1, float z1) const {
            // Exchange endpoints by bit mask so the support vertices keep exact float bits.
            const auto ax = _mm_set1_ps(x0), ay = _mm_set1_ps(y0), az = _mm_set1_ps(z0);
            const auto bx = _mm_set1_ps(x1), by = _mm_set1_ps(y1), bz = _mm_set1_ps(z1);
            const auto dx = _mm_and_ps(positiveX, _mm_xor_ps(ax, bx));
            const auto dy = _mm_and_ps(positiveY, _mm_xor_ps(ay, by));
            const auto dz = _mm_and_ps(positiveZ, _mm_xor_ps(az, bz));
            const auto distance = [&](__m128 a, __m128 b, __m128 c) {
                const auto xy = _mm_add_ps(_mm_mul_ps(x, _mm_xor_ps(a, dx)),
                                           _mm_mul_ps(y, _mm_xor_ps(b, dy)));
                return _mm_add_ps(_mm_add_ps(xy, _mm_mul_ps(z, _mm_xor_ps(c, dz))), w);
            };
            const auto zero = _mm_setzero_ps();
            if (_mm_movemask_ps(_mm_cmplt_ps(distance(ax, ay, az), zero)))
                return kFrustumOutside;
            const auto inner = distance(bx, by, bz);
            return FrustumMaskFrom<4>(planes, x0, y0, z0, x1, y1, z1,
                                      _mm_movemask_ps(_mm_cmplt_ps(inner, zero)),
                                      _mm_movemask_ps(_mm_cmpunord_ps(inner, inner)));
        }
#elif (defined(__clang__) || defined(__GNUC__)) && defined(__ARM_NEON)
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

    // Six clipping planes in structure-of-arrays form: x[i], y[i], z[i] and w[i] belong to
    // plane i. Lanes 6 and 7 are padding with zero x/y/z and a huge w, so they never reject a
    // box. SIMD tests run on this form (four planes per 128-bit register) instead of the
    // row-major Frustum::planes, which stays the human-readable and serialized layout.
    struct alignas(16) FrustumSoa {
        float x[8] = {};
        float y[8] = {};
        float z[8] = {};
        float w[8] = {0, 0, 0, 0, 0, 0, 1.0e30f, 1.0e30f};
    };

    // Fills `out` from row-major planes in the same order as Frustum::planes.
    inline void PrepareFrustumSoa(const float (&planes)[6][4], FrustumSoa& out) {
        for (int i = 0; i < 6; ++i) {
            out.x[i] = planes[i][0];
            out.y[i] = planes[i][1];
            out.z[i] = planes[i][2];
            out.w[i] = planes[i][3];
        }
        for (int i = 6; i < 8; ++i) {
            out.x[i] = 0.0f;
            out.y[i] = 0.0f;
            out.z[i] = 0.0f;
            out.w[i] = 1.0e30f;
        }
    }

    namespace frustum_detail {
        // Bit i is set when the farthest corner of the box is behind plane i. The two dummy
        // lanes never produce a negative distance.
        inline unsigned OutsideBits(const FrustumSoa& p, float x0, float y0, float z0, float x1, float y1,
                                    float z1) {
#if defined(__SSE2__) || defined(_M_X64)
            const __m128 zero = _mm_setzero_ps();
            const __m128 bx0 = _mm_set1_ps(x0), by0 = _mm_set1_ps(y0), bz0 = _mm_set1_ps(z0);
            const __m128 bx1 = _mm_set1_ps(x1), by1 = _mm_set1_ps(y1), bz1 = _mm_set1_ps(z1);
            unsigned bits = 0;
            for (int i = 0; i < 2; ++i) {
                const __m128 px = _mm_load_ps(p.x + i * 4), py = _mm_load_ps(p.y + i * 4);
                const __m128 pz = _mm_load_ps(p.z + i * 4), pw = _mm_load_ps(p.w + i * 4);
                // Same per-plane choice as the scalar expression: coefficient >= 0 takes x1.
                // _mm_cmple_ps is false for NaN, which selects the low corner like `>= 0` does.
                const __m128 gx = _mm_cmple_ps(zero, px), gy = _mm_cmple_ps(zero, py),
                             gz = _mm_cmple_ps(zero, pz);
                const __m128 sx = _mm_or_ps(_mm_and_ps(gx, bx1), _mm_andnot_ps(gx, bx0));
                const __m128 sy = _mm_or_ps(_mm_and_ps(gy, by1), _mm_andnot_ps(gy, by0));
                const __m128 sz = _mm_or_ps(_mm_and_ps(gz, bz1), _mm_andnot_ps(gz, bz0));
                // Keep the scalar association ((px*sx + py*sy) + pz*sz) + pw.
                __m128 d = _mm_add_ps(_mm_mul_ps(px, sx), _mm_mul_ps(py, sy));
                d = _mm_add_ps(d, _mm_mul_ps(pz, sz));
                d = _mm_add_ps(d, pw);
                bits |= static_cast<unsigned>(_mm_movemask_ps(_mm_cmplt_ps(d, zero))) << (i * 4);
            }
            return bits & 0x3Fu;
#else
            unsigned bits = 0;
            for (unsigned i = 0; i < 6; ++i) {
                const float maxDistance = p.x[i] * (p.x[i] >= 0 ? x1 : x0) +
                                          p.y[i] * (p.y[i] >= 0 ? y1 : y0) +
                                          p.z[i] * (p.z[i] >= 0 ? z1 : z0) + p.w[i];
                if (maxDistance < 0.0f)
                    bits |= 1u << i;
            }
            return bits;
#endif
        }

        // `intersecting`: bit i when the nearest corner is behind plane i.
        // `unknown`: bit i when the nearest distance is unordered (NaN), matching FrustumPlaneMask.
        inline void NearBits(const FrustumSoa& p, float x0, float y0, float z0, float x1, float y1, float z1,
                             unsigned& intersecting, unsigned& unknown) {
#if defined(__SSE2__) || defined(_M_X64)
            const __m128 zero = _mm_setzero_ps();
            const __m128 bx0 = _mm_set1_ps(x0), by0 = _mm_set1_ps(y0), bz0 = _mm_set1_ps(z0);
            const __m128 bx1 = _mm_set1_ps(x1), by1 = _mm_set1_ps(y1), bz1 = _mm_set1_ps(z1);
            unsigned negative = 0, nonnegative = 0;
            for (int i = 0; i < 2; ++i) {
                const __m128 px = _mm_load_ps(p.x + i * 4), py = _mm_load_ps(p.y + i * 4);
                const __m128 pz = _mm_load_ps(p.z + i * 4), pw = _mm_load_ps(p.w + i * 4);
                // The nearest corner: coefficient >= 0 takes x0, coefficient < 0 takes x1.
                const __m128 gx = _mm_cmple_ps(zero, px), gy = _mm_cmple_ps(zero, py),
                             gz = _mm_cmple_ps(zero, pz);
                const __m128 sx = _mm_or_ps(_mm_and_ps(gx, bx0), _mm_andnot_ps(gx, bx1));
                const __m128 sy = _mm_or_ps(_mm_and_ps(gy, by0), _mm_andnot_ps(gy, by1));
                const __m128 sz = _mm_or_ps(_mm_and_ps(gz, bz0), _mm_andnot_ps(gz, bz1));
                __m128 d = _mm_add_ps(_mm_mul_ps(px, sx), _mm_mul_ps(py, sy));
                d = _mm_add_ps(d, _mm_mul_ps(pz, sz));
                d = _mm_add_ps(d, pw);
                negative |= static_cast<unsigned>(_mm_movemask_ps(_mm_cmplt_ps(d, zero))) << (i * 4);
                // 0 <= d is ordered and false for NaN, so NaN lanes fall into `unknown`.
                nonnegative |= static_cast<unsigned>(_mm_movemask_ps(_mm_cmple_ps(zero, d))) << (i * 4);
            }
            intersecting = negative & 0x3Fu;
            unknown = (~(negative | nonnegative)) & 0x3Fu;
#else
            intersecting = 0;
            unknown = 0;
            for (unsigned i = 0; i < 6; ++i) {
                const float minDistance = p.x[i] * (p.x[i] >= 0 ? x0 : x1) +
                                          p.y[i] * (p.y[i] >= 0 ? y0 : y1) +
                                          p.z[i] * (p.z[i] >= 0 ? z0 : z1) + p.w[i];
                if (minDistance < 0.0f)
                    intersecting |= 1u << i;
                else if (!(minDistance >= 0.0f))
                    unknown |= 1u << i;
            }
#endif
        }
    }

    // SIMD overloads for a prepared FrustumSoa. They give the same answers as the row-major
    // functions above for every input, including NaN coordinates and coefficients.
    inline bool FrustumVisible(const FrustumSoa& planes, float x0, float y0, float z0, float x1, float y1,
                               float z1) {
        return frustum_detail::OutsideBits(planes, x0, y0, z0, x1, y1, z1) == 0;
    }

    inline uint8_t FrustumPlaneMask(const FrustumSoa& planes, float x0, float y0, float z0, float x1,
                                    float y1, float z1) {
        if (frustum_detail::OutsideBits(planes, x0, y0, z0, x1, y1, z1) != 0)
            return kFrustumOutside;
        unsigned intersecting = 0, unknown = 0;
        frustum_detail::NearBits(planes, x0, y0, z0, x1, y1, z1, intersecting, unknown);
        return static_cast<uint8_t>(intersecting ? intersecting | unknown : 0u);
    }

    inline bool FrustumVisibleMasked(const FrustumSoa& planes, unsigned active, float x0, float y0, float z0,
                                     float x1, float y1, float z1) {
        if (active == kAllFrustumPlanes)
            return FrustumVisible(planes, x0, y0, z0, x1, y1, z1);
        return (frustum_detail::OutsideBits(planes, x0, y0, z0, x1, y1, z1) & active) == 0;
    }

    inline bool FrustumSectionVisible(const FrustumSoa& planes, unsigned active, float x0, float parentLo,
                                      float parentHi, float z0, float y0, float y1, float x1, float z1) {
        if (!active)
            return true;
        if (!(y0 >= parentLo && y1 <= parentHi))
            active = kAllFrustumPlanes;
        return FrustumVisibleMasked(planes, active, x0, y0, z0, x1, y1, z1);
    }
}
