#pragma once

#include "render/UiPrimitives.hpp"
#include <algorithm>
#include <cmath>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

namespace perlin::gpu {
    inline void ScalarSphere(const UiVertex* v, uint32_t n, float out[4]) {
        if (!n) {
            out[0] = out[1] = out[2] = 0;
            out[3] = -1;
            return;
        }
#if defined(__SSE2__) || defined(_M_X64)
        // The vertex is the first operand of minps/maxps: a NaN coordinate is ignored, the
        // same result as std::min/std::max(lo, p) in the scalar loop.
        __m128 lo = _mm_set_ps(0.0f, v[0].z, v[0].y, v[0].x);
        __m128 hi = lo;
        for (uint32_t i = 1; i < n; i++) {
            const __m128 p = _mm_set_ps(0.0f, v[i].z, v[i].y, v[i].x);
            lo = _mm_min_ps(p, lo);
            hi = _mm_max_ps(p, hi);
        }
        alignas(16) float l[4], h[4];
        _mm_store_ps(l, lo);
        _mm_store_ps(h, hi);
        for (int k = 0; k < 3; k++)
            out[k] = (l[k] + h[k]) * 0.5f;
        const __m128 cx = _mm_set1_ps(out[0]), cy = _mm_set1_ps(out[1]), cz = _mm_set1_ps(out[2]);
        __m128 r2 = _mm_setzero_ps();
        for (uint32_t i = 0; i < n; i++) {
            const __m128 dx = _mm_sub_ps(_mm_set1_ps(v[i].x), cx);
            const __m128 dy = _mm_sub_ps(_mm_set1_ps(v[i].y), cy);
            const __m128 dz = _mm_sub_ps(_mm_set1_ps(v[i].z), cz);
            const __m128 d2 =
                _mm_add_ps(_mm_add_ps(_mm_mul_ps(dx, dx), _mm_mul_ps(dy, dy)), _mm_mul_ps(dz, dz));
            r2 = _mm_max_ps(d2, r2);
        }
        // Every lane of r2 holds the same value.
        out[3] = std::sqrt(_mm_cvtss_f32(r2));
#else
        float lo[3] = {v[0].x, v[0].y, v[0].z}, hi[3] = {v[0].x, v[0].y, v[0].z};
        for (uint32_t i = 1; i < n; i++) {
            const float p[3] = {v[i].x, v[i].y, v[i].z};
            for (int k = 0; k < 3; k++) {
                lo[k] = std::min(lo[k], p[k]);
                hi[k] = std::max(hi[k], p[k]);
            }
        }
        float r2 = 0;
        for (int k = 0; k < 3; k++)
            out[k] = (lo[k] + hi[k]) * 0.5f;
        for (uint32_t i = 0; i < n; i++) {
            const float dx = v[i].x - out[0], dy = v[i].y - out[1], dz = v[i].z - out[2];
            r2 = std::max(r2, dx * dx + dy * dy + dz * dz);
        }
        out[3] = std::sqrt(r2);
#endif
    }

    // Four independent reductions let the compiler process a quad in parallel.
    // Keep the original distance expression and use the exact farthest vertex.
    inline void UiSphere(const UiVertex* v, uint32_t n, float out[4]) {
        if (n < 16 || n % 4 != 0) {
            ScalarSphere(v, n, out);
            return;
        }
#if defined(__SSE2__) || defined(_M_X64)
        // Lane j folds vertex i + j, the same four accumulators as the scalar loop.
        __m128 lx = _mm_set1_ps(v[0].x), ly = _mm_set1_ps(v[0].y), lz = _mm_set1_ps(v[0].z);
        __m128 hx = lx, hy = ly, hz = lz;
        for (uint32_t i = 0; i < n; i += 4) {
            const __m128 px = _mm_set_ps(v[i + 3].x, v[i + 2].x, v[i + 1].x, v[i].x);
            const __m128 py = _mm_set_ps(v[i + 3].y, v[i + 2].y, v[i + 1].y, v[i].y);
            const __m128 pz = _mm_set_ps(v[i + 3].z, v[i + 2].z, v[i + 1].z, v[i].z);
            lx = _mm_min_ps(px, lx);
            ly = _mm_min_ps(py, ly);
            lz = _mm_min_ps(pz, lz);
            hx = _mm_max_ps(px, hx);
            hy = _mm_max_ps(py, hy);
            hz = _mm_max_ps(pz, hz);
        }
        alignas(16) float l[3][4], h[3][4];
        _mm_store_ps(l[0], lx);
        _mm_store_ps(l[1], ly);
        _mm_store_ps(l[2], lz);
        _mm_store_ps(h[0], hx);
        _mm_store_ps(h[1], hy);
        _mm_store_ps(h[2], hz);
        for (int k = 0; k < 3; k++)
            out[k] = (*std::min_element(l[k], l[k] + 4) + *std::max_element(h[k], h[k] + 4)) * 0.5f;
        const __m128 cx = _mm_set1_ps(out[0]), cy = _mm_set1_ps(out[1]), cz = _mm_set1_ps(out[2]);
        __m128 radii = _mm_setzero_ps();
        for (uint32_t i = 0; i < n; i += 4) {
            const __m128 dx = _mm_sub_ps(_mm_set_ps(v[i + 3].x, v[i + 2].x, v[i + 1].x, v[i].x), cx);
            const __m128 dy = _mm_sub_ps(_mm_set_ps(v[i + 3].y, v[i + 2].y, v[i + 1].y, v[i].y), cy);
            const __m128 dz = _mm_sub_ps(_mm_set_ps(v[i + 3].z, v[i + 2].z, v[i + 1].z, v[i].z), cz);
            const __m128 d2 =
                _mm_add_ps(_mm_add_ps(_mm_mul_ps(dx, dx), _mm_mul_ps(dy, dy)), _mm_mul_ps(dz, dz));
            radii = _mm_max_ps(d2, radii);
        }
        alignas(16) float r[4];
        _mm_store_ps(r, radii);
        out[3] = std::sqrt(*std::max_element(r, r + 4));
#else
        float lx[4], ly[4], lz[4], hx[4], hy[4], hz[4];
        for (unsigned j = 0; j < 4; ++j) {
            lx[j] = hx[j] = v[0].x;
            ly[j] = hy[j] = v[0].y;
            lz[j] = hz[j] = v[0].z;
        }
        for (uint32_t i = 0; i < n; i += 4) {
            for (unsigned j = 0; j < 4; ++j) {
                const auto& p = v[i + j];
                lx[j] = std::min(lx[j], p.x);
                ly[j] = std::min(ly[j], p.y);
                lz[j] = std::min(lz[j], p.z);
                hx[j] = std::max(hx[j], p.x);
                hy[j] = std::max(hy[j], p.y);
                hz[j] = std::max(hz[j], p.z);
            }
        }
        const auto center = [](const float* l, const float* h) {
            return (*std::min_element(l, l + 4) + *std::max_element(h, h + 4)) * 0.5f;
        };
        out[0] = center(lx, hx);
        out[1] = center(ly, hy);
        out[2] = center(lz, hz);
        float radii[4] = {};
        for (uint32_t i = 0; i < n; i += 4) {
            for (unsigned j = 0; j < 4; ++j) {
                const auto& p = v[i + j];
                const float dx = p.x - out[0], dy = p.y - out[1], dz = p.z - out[2];
                radii[j] = std::max(radii[j], dx * dx + dy * dy + dz * dz);
            }
        }
        out[3] = std::sqrt(*std::max_element(radii, radii + 4));
#endif
    }
}
