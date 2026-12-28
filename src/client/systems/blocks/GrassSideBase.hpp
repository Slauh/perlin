#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#endif

namespace perlin {
    inline constexpr uint8_t kGrassMaskAlphaThreshold = 128;

    // A grass side is drawn as an opaque base face plus the biome-tinted grass mask on a quad raised slightly
    // off the face. Seen at an angle, the raised mask uncovers a thin strip of the base along the mask's edges.
    // The base's grass texels therefore take the default grass color, as Java's side texture does, instead of
    // keeping the untinted grey mask artwork. `rgba` holds the base tile with the mask in its alpha channel;
    // every texel comes out opaque.
    inline void TintGrassSideBase(std::span<uint8_t> rgba, const std::array<float, 3>& grass) {
        size_t i = 0;
#if defined(__SSE2__) || defined(_M_X64)
        // Four pixels per iteration: alpha >= 128 scales RGB by the float colour and rounds
        // the same float expression the scalar loop uses; alpha becomes 255 everywhere.
        const __m128i zero = _mm_setzero_si128();
        const __m128 scale = _mm_set_ps(0.0f, grass[2], grass[1], grass[0]);
        const __m128 half = _mm_set1_ps(0.5f);
        const __m128i threshold = _mm_set1_epi32(static_cast<int>(kGrassMaskAlphaThreshold) - 1);
        const __m128i alphaBits = _mm_set_epi32(255, 0, 0, 0);
        for (; i + 4 <= rgba.size() / 4; i += 4) {
            uint8_t* px = rgba.data() + i * 4;
            const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(px));
            const auto two = [&](__m128i x) {
                // x: two RGBA pixels as 16-bit lanes.
                const __m128i p0 = _mm_unpacklo_epi16(x, zero); // [R0,G0,B0,A0] as 32-bit lanes
                const __m128i p1 = _mm_unpackhi_epi16(x, zero); // [R1,G1,B1,A1]
                const auto tint = [&](__m128i p) {
                    const __m128i scaled =
                        _mm_cvttps_epi32(_mm_add_ps(_mm_mul_ps(_mm_cvtepi32_ps(p), scale), half));
                    const __m128i alpha = _mm_shuffle_epi32(p, _MM_SHUFFLE(3, 3, 3, 3));
                    const __m128i opaque = _mm_cmpgt_epi32(alpha, threshold);
                    return _mm_or_si128(
                        _mm_or_si128(_mm_and_si128(opaque, scaled), _mm_andnot_si128(opaque, p)), alphaBits);
                };
                return _mm_packs_epi32(tint(p0), tint(p1));
            };
            const __m128i out =
                _mm_packus_epi16(two(_mm_unpacklo_epi8(v, zero)), two(_mm_unpackhi_epi8(v, zero)));
            _mm_storeu_si128(reinterpret_cast<__m128i*>(px), out);
        }
#endif
        for (; i < rgba.size() / 4; ++i) {
            uint8_t* px = rgba.data() + i * 4;
            if (px[3] >= kGrassMaskAlphaThreshold)
                for (size_t c = 0; c < 3; ++c)
                    px[c] = static_cast<uint8_t>(static_cast<float>(px[c]) * grass[c] + 0.5f);
            px[3] = 255;
        }
    }
}
