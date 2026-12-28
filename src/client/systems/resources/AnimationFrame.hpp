#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#if defined(__ARM_NEON)
#include <arm_neon.h>
#elif defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

namespace perlin {
    // Return true only when the visible RGBA payload changes. Keep flipbook
    // interpolation, rounding and the nearly transparent sample rule exact.
    inline bool UpdateAnimationFrame(uint8_t* dst, const uint8_t* current, const uint8_t* next, size_t bytes,
                                     uint64_t ticks, uint64_t subframe) {
        if (subframe == 0 || current == next) {
            if (std::memcmp(dst, current, bytes) == 0)
                return false;
            std::memcpy(dst, current, bytes);
            return true;
        }
        // For 8-bit channels truncating the weight costs less than 255 units
        // in Q24. Bias ties upward. The closest non-tie lies at least
        // 2^24 / (2 * ticks) >= 512 units away, beyond the combined error.
        constexpr uint32_t one = 1u << 24;
        const bool fixed = ticks <= 16384;
        const uint32_t weight = fixed ? static_cast<uint32_t>(subframe * one / ticks) : 0;
        bool changed = false;
        size_t i = 0;
#if defined(__ARM_NEON)
        if (fixed && bytes >= 32) {
            uint8x8_t differences = vdup_n_u8(0);
            const auto blend = [&](uint16x4_t a, uint16x4_t b) {
                auto sum = vmlaq_n_u32(vdupq_n_u32(one / 2 + 255), vmovl_u16(a), one - weight);
                return vshrn_n_u32(vmlaq_n_u32(sum, vmovl_u16(b), weight), 16);
            };
            for (; i + 32 <= bytes; i += 32) {
                const auto a = vld4_u8(current + i);
                const auto b = vld4_u8(next + i);
                const auto old = vld4_u8(dst + i);
                const auto skipA = vcle_u8(a.val[3], vdup_n_u8(2));
                const auto skipB = vcle_u8(b.val[3], vdup_n_u8(2));
                uint8x8x4_t out;
                for (int c = 0; c < 4; ++c) {
                    const auto x = vmovl_u8(a.val[c]), y = vmovl_u8(b.val[c]);
                    const auto low = blend(vget_low_u16(x), vget_low_u16(y));
                    const auto high = blend(vget_high_u16(x), vget_high_u16(y));
                    const auto mixed = vshrn_n_u16(vcombine_u16(low, high), 8);
                    out.val[c] = vbsl_u8(skipA, b.val[c], vbsl_u8(skipB, a.val[c], mixed));
                    differences = vorr_u8(differences, veor_u8(old.val[c], out.val[c]));
                }
                vst4_u8(dst + i, out);
            }
            changed = vget_lane_u64(vreinterpret_u64_u8(differences), 0) != 0;
        }
#endif
#if defined(__SSE2__) || defined(_M_X64)
        if (fixed && bytes >= 16) {
            const __m128i zero = _mm_setzero_si128();
            const __m128i two = _mm_set1_epi8(2);
            const __m128i bias = _mm_set1_epi32(static_cast<int>(one / 2 + 255));
            // d * weight = d * (wHi * 4096 + wLo); both halves fit signed 16-bit for
            // pmaddwd, and the 32-bit result is exact modulo 2^32.
            const __m128i wHi = _mm_set1_epi32(static_cast<int>(weight >> 12));
            const __m128i wLo = _mm_set1_epi32(static_cast<int>(weight & 0xFFF));
            __m128i differences = zero;
            for (; i + 16 <= bytes; i += 16) {
                const __m128i a = _mm_loadu_si128(reinterpret_cast<const __m128i*>(current + i));
                const __m128i b = _mm_loadu_si128(reinterpret_cast<const __m128i*>(next + i));
                const __m128i old = _mm_loadu_si128(reinterpret_cast<const __m128i*>(dst + i));
                const __m128i aLo = _mm_unpacklo_epi8(a, zero), aHi = _mm_unpackhi_epi8(a, zero);
                const __m128i bLo = _mm_unpacklo_epi8(b, zero), bHi = _mm_unpackhi_epi8(b, zero);
                const auto pixel = [&](__m128i av, __m128i bv) {
                    const __m128i d = _mm_sub_epi32(bv, av);
                    const __m128i product =
                        _mm_add_epi32(_mm_slli_epi32(_mm_madd_epi16(d, wHi), 12), _mm_madd_epi16(d, wLo));
                    const __m128i sum = _mm_add_epi32(_mm_add_epi32(_mm_slli_epi32(av, 24), product), bias);
                    return _mm_srli_epi32(sum, 24);
                };
                const __m128i p0 = pixel(_mm_unpacklo_epi16(aLo, zero), _mm_unpacklo_epi16(bLo, zero));
                const __m128i p1 = pixel(_mm_unpackhi_epi16(aLo, zero), _mm_unpackhi_epi16(bLo, zero));
                const __m128i p2 = pixel(_mm_unpacklo_epi16(aHi, zero), _mm_unpacklo_epi16(bHi, zero));
                const __m128i p3 = pixel(_mm_unpackhi_epi16(aHi, zero), _mm_unpackhi_epi16(bHi, zero));
                const __m128i mixed = _mm_packus_epi16(_mm_packs_epi32(p0, p1), _mm_packs_epi32(p2, p3));
                // Alpha occupies the high byte of each RGBA word; arithmetic shift
                // turns its zero/nonzero test into a mask for the whole pixel.
                const __m128i skipA = _mm_srai_epi32(_mm_cmpeq_epi8(_mm_subs_epu8(a, two), zero), 31);
                const __m128i skipB = _mm_srai_epi32(_mm_cmpeq_epi8(_mm_subs_epu8(b, two), zero), 31);
                const __m128i fromA = _mm_or_si128(_mm_and_si128(skipB, a), _mm_andnot_si128(skipB, mixed));
                const __m128i out = _mm_or_si128(_mm_and_si128(skipA, b), _mm_andnot_si128(skipA, fromA));
                differences = _mm_or_si128(differences, _mm_xor_si128(old, out));
                _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i), out);
            }
            changed = _mm_movemask_epi8(_mm_cmpeq_epi8(differences, zero)) != 0xFFFF;
        }
#endif
        for (; i < bytes; i += 4) {
            if (current[i + 3] <= 2 || next[i + 3] <= 2) {
                const auto* sample = (current[i + 3] <= 2 ? next : current) + i;
                if (std::memcmp(dst + i, sample, 4) != 0) {
                    std::memcpy(dst + i, sample, 4);
                    changed = true;
                }
                continue;
            }
            for (size_t c = i; c < i + 4; ++c) {
                const auto value = static_cast<uint8_t>(
                    fixed ? (current[c] * (one - weight) + next[c] * weight + one / 2 + 255) >> 24
                          : (current[c] * (ticks - subframe) + next[c] * subframe + ticks / 2) / ticks);
                changed |= dst[c] != value;
                dst[c] = value;
            }
        }
        return changed;
    }
}
