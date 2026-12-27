#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace perlin::gpu {
    // Union of all draws in the transparent first-person layer, in top-left UVs.
    struct HandBlurBounds {
        float left = 1, top = 1, right = 0, bottom = 0;
        bool fallback = false;

        void Include(const float* clip, const float* sphere) {
            if (fallback)
                return;
            if (!(sphere[3] > 0.0f) || !std::isfinite(sphere[3])) {
                fallback = true;
                return;
            }
            // Test the sphere against homogeneous clip planes. No divide by w,
            // so a partially clipped mesh cannot flip a projected bound.
            const float radius = sphere[3] * 1.001f;
            const float radius2 = radius * radius;
            const auto upper = [&](int axis, float sign) {
                float lo = -1.0f, hi = 1.0f;
                for (int i = 0; i < 7; ++i) {
                    const float t = (lo + hi) * 0.5f;
                    float d = sign * clip[12 + axis] - t * clip[15];
                    float norm2 = 0.0f;
                    for (int j = 0; j < 3; ++j) {
                        const float p = sign * clip[4 * j + axis] - t * clip[4 * j + 3];
                        d += p * sphere[j];
                        norm2 += p * p;
                    }
                    // Only shrink if every point satisfies sign*axis < t*w.
                    const float distance = -d - 0.0001f;
                    if (distance > 0.0f && distance * distance > norm2 * radius2)
                        hi = t;
                    else
                        lo = t;
                }
                return 0.5f * (hi + 1.0f);
            };
            left = std::min(left, 1.0f - upper(0, -1));
            right = std::max(right, upper(0, 1));
            top = std::min(top, 1.0f - upper(1, 1));
            bottom = std::max(bottom, upper(1, -1));
        }

        struct Rect {
            int32_t x, y;
            uint32_t width, height;
        };

        Rect Scissor(uint32_t w, uint32_t h) const {
            if (fallback || left >= right || top >= bottom)
                return {0, 0, w, h};
            // Nine one-pixel taps per side plus bilinear and rounding margins.
            constexpr int pad = 12;
            const int l = std::max(0, static_cast<int>(left * w) - pad);
            const int t = std::max(0, static_cast<int>(top * h) - pad);
            const int r = std::min(static_cast<int>(w), static_cast<int>(right * w) + pad);
            const int b = std::min(static_cast<int>(h), static_cast<int>(bottom * h) + pad);
            return {l, t, static_cast<uint32_t>(r - l), static_cast<uint32_t>(b - t)};
        }
    };
}
