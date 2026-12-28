#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

namespace perlin::ui::draw {
    // dst.rgb = (src.rgb * src.a + 127) / 255, dst.a = src.a, exactly as the scalar formula.
    // Works in place (dst == src) and on unaligned buffers.
    inline void PremultiplyPixels(uint8_t* dst, const uint8_t* src, size_t pixels) {
        size_t i = 0;
#if defined(__SSE2__) || defined(_M_X64)
        // Four RGBA pixels per iteration. The 16-bit products fit; floor(t / 255) is
        // (t + 1 + (t >> 8)) >> 8 for every t = c * a + 127 <= 65152.
        const __m128i zero = _mm_setzero_si128();
        const __m128i add127 = _mm_set1_epi16(127);
        const __m128i ones = _mm_set1_epi16(1);
        const __m128i keepRgb = _mm_set_epi16(0, -1, -1, -1, 0, -1, -1, -1);
        const __m128i keepAlpha = _mm_set_epi16(-1, 0, 0, 0, -1, 0, 0, 0);
        for (; i + 4 <= pixels; i += 4) {
            const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(src + i * 4));
            const auto premul = [&](__m128i x) {
                // x holds two pixels as [R, G, B, A, R, G, B, A] 16-bit lanes.
                const __m128i alpha = _mm_shufflehi_epi16(_mm_shufflelo_epi16(x, 0xFF), 0xFF);
                const __m128i t = _mm_add_epi16(_mm_mullo_epi16(x, alpha), add127);
                const __m128i q =
                    _mm_srli_epi16(_mm_add_epi16(_mm_add_epi16(t, ones), _mm_srli_epi16(t, 8)), 8);
                return _mm_or_si128(_mm_and_si128(q, keepRgb), _mm_and_si128(x, keepAlpha));
            };
            const __m128i out =
                _mm_packus_epi16(premul(_mm_unpacklo_epi8(v, zero)), premul(_mm_unpackhi_epi8(v, zero)));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(dst + i * 4), out);
        }
#endif
        for (; i < pixels; ++i) {
            const unsigned a = src[i * 4 + 3];
            if (a != 255 || dst != src) {
                dst[i * 4] = static_cast<uint8_t>((src[i * 4] * a + 127) / 255);
                dst[i * 4 + 1] = static_cast<uint8_t>((src[i * 4 + 1] * a + 127) / 255);
                dst[i * 4 + 2] = static_cast<uint8_t>((src[i * 4 + 2] * a + 127) / 255);
                dst[i * 4 + 3] = static_cast<uint8_t>(a);
            }
        }
    }

    // The bitmap atlas is mostly zero-filled until glyphs are requested.
    // Accept both in-place pixels and a separate tightly packed destination.
    inline void PremultiplyRgba(uint8_t* dst, const uint8_t* src, size_t pixels) {
        constexpr uint8_t blank[64] = {};
        while (pixels) {
            if (pixels >= 16 && std::memcmp(src, blank, sizeof(blank)) == 0) {
                if (src != dst)
                    std::memset(dst, 0, sizeof(blank));
                src += 64;
                dst += 64;
                pixels -= 16;
                continue;
            }
            const size_t count = pixels < 16 ? pixels : 16;
            PremultiplyPixels(dst, src, count);
            src += count * 4;
            dst += count * 4;
            pixels -= count;
        }
    }

    // Rec. 709 luma with weights (54, 183, 19) / 256, rounded half up; alpha is kept.
    // Four pixels per iteration.
    inline void GrayscaleRgba(uint8_t* pixels, size_t count) {
        size_t i = 0;
#if defined(__SSE2__) || defined(_M_X64)
        const __m128i zero = _mm_setzero_si128();
        // Per RGBA pixel: [54, 183, 19, 0] as 16-bit weights next to two pixels.
        const __m128i weights = _mm_set_epi16(0, 19, 183, 54, 0, 19, 183, 54);
        const __m128i add128 = _mm_set1_epi32(128);
        const __m128i keepAlpha = _mm_set_epi16(-1, 0, 0, 0, -1, 0, 0, 0);
        for (; i + 4 <= count; i += 4) {
            const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(pixels + i * 4));
            const auto gray = [&](__m128i x) {
                // x: two RGBA pixels as 16-bit lanes.
                __m128i m = _mm_madd_epi16(x, weights); // [R0*54+G0*183, B0*19, R1*54+G1*183, B1*19]
                m = _mm_add_epi32(m, _mm_shuffle_epi32(m, _MM_SHUFFLE(2, 3, 0, 1)));
                m = _mm_srli_epi32(_mm_add_epi32(m, add128), 8); // lanes 0 and 2 hold the two lumas
                const __m128i first = _mm_shuffle_epi32(m, _MM_SHUFFLE(0, 0, 0, 0));
                const __m128i second = _mm_shuffle_epi32(m, _MM_SHUFFLE(2, 2, 2, 2));
                // Lumas are at most 255, so signed saturation is exact: [L0,L0,L0,L0, L1,L1,L1,L1].
                const __m128i luma = _mm_packs_epi32(first, second);
                return _mm_or_si128(_mm_andnot_si128(keepAlpha, luma), _mm_and_si128(x, keepAlpha));
            };
            const __m128i out =
                _mm_packus_epi16(gray(_mm_unpacklo_epi8(v, zero)), gray(_mm_unpackhi_epi8(v, zero)));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(pixels + i * 4), out);
        }
#endif
        for (; i < count; ++i) {
            uint8_t* px = pixels + i * 4;
            const uint8_t v = static_cast<uint8_t>((54u * px[0] + 183u * px[1] + 19u * px[2] + 128u) / 256u);
            px[0] = px[1] = px[2] = v;
        }
    }

    // Calls upload(first row, rows) for each band of the region with pixels in it.
    template <class Upload>
    void ForEachInkBand(const uint8_t* region, size_t stride, size_t rowBytes, int height, Upload&& upload) {
        constexpr int step = 16;
        const auto blank = [&](int row) {
            const uint8_t* pixels = region + static_cast<size_t>(row) * stride;
            return pixels[0] == 0 && std::memcmp(pixels, pixels + 1, rowBytes - 1) == 0;
        };
        int first = -1;
        for (int row = 0; row < height; row += step) {
            const int end = row + step < height ? row + step : height;
            int inked = row;
            while (inked < end && blank(inked))
                ++inked;
            if (inked < end) {
                if (first < 0)
                    first = row;
            } else if (first >= 0) {
                upload(first, row - first);
                first = -1;
            }
        }
        if (first >= 0)
            upload(first, height - first);
    }
}
