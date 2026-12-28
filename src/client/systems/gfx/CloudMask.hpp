#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

namespace perlin {
    // Converts the cloud texture into the two masks the shaders sample: red keeps the
    // alpha >= 2 silhouette, alpha keeps either the alpha or red channel at >= 10
    // depending on which one carries the cloud shape.
    inline void ConvertCloudMasks(std::span<uint8_t> pixels) {
        const size_t size = pixels.size();
        unsigned char lowest = 255, highest = 0;
        size_t i = 0;
#if defined(__SSE2__) || defined(_M_X64)
        const __m128i alphaMask = _mm_set1_epi32(static_cast<int>(0xFF000000u));
        const __m128i nonAlphaMask = _mm_set1_epi32(0x00FFFFFF);
        __m128i minv = _mm_set1_epi8(-1);
        __m128i maxv = _mm_setzero_si128();
        for (; i + 16 <= size; i += 16) {
            const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(pixels.data() + i));
            // Non-alpha bytes become 0xFF for the minimum and 0 for the maximum so
            // both reductions report the alpha channel alone.
            minv = _mm_min_epu8(minv, _mm_or_si128(_mm_and_si128(v, alphaMask), nonAlphaMask));
            maxv = _mm_max_epu8(maxv, _mm_and_si128(v, alphaMask));
        }
        alignas(16) uint8_t mn[16], mx[16];
        _mm_store_si128(reinterpret_cast<__m128i*>(mn), minv);
        _mm_store_si128(reinterpret_cast<__m128i*>(mx), maxv);
        for (int k = 0; k < 16; ++k) {
            lowest = std::min(lowest, mn[k]);
            highest = std::max(highest, mx[k]);
        }
#endif
        for (; i + 3 < size; i += 4) {
            lowest = std::min(lowest, pixels[i + 3]);
            highest = std::max(highest, pixels[i + 3]);
        }
        const bool byAlpha = lowest != highest;
        i = 0;
#if defined(__SSE2__) || defined(_M_X64)
        const __m128i zero = _mm_setzero_si128();
        const __m128i ones = _mm_set1_epi8(-1);
        const __m128i below2 = _mm_set1_epi8(1);
        const __m128i below10 = _mm_set1_epi8(9);
        const __m128i greenBlue = _mm_set1_epi32(0x00FFFF00);
        for (; i + 16 <= size; i += 16) {
            const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(pixels.data() + i));
            // Unsigned >= threshold: saturated subtract of threshold-1 is nonzero.
            const __m128i alphaAtLeast2 =
                _mm_and_si128(_mm_xor_si128(_mm_cmpeq_epi8(_mm_subs_epu8(v, below2), zero), ones), alphaMask);
            // Put the red byte where alpha lives so both mask choices compare alike.
            const __m128i mask = byAlpha ? v : _mm_slli_epi32(v, 24);
            const __m128i maskAtLeast10 = _mm_and_si128(
                _mm_xor_si128(_mm_cmpeq_epi8(_mm_subs_epu8(mask, below10), zero), ones), alphaMask);
            const __m128i out =
                _mm_or_si128(_mm_or_si128(_mm_srli_epi32(alphaAtLeast2, 24), greenBlue), maskAtLeast10);
            _mm_storeu_si128(reinterpret_cast<__m128i*>(pixels.data() + i), out);
        }
#endif
        for (; i + 3 < size; i += 4) {
            const uint8_t alpha = pixels[i + 3];
            const uint8_t mask = byAlpha ? alpha : pixels[i];
            pixels[i] = alpha >= 2 ? 255 : 0;
            pixels[i + 1] = pixels[i + 2] = 255;
            pixels[i + 3] = mask >= 10 ? 255 : 0;
        }
    }
}
