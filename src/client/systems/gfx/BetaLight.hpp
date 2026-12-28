#pragma once
#include <algorithm>
#include <array>

namespace perlin::beta_light {
    // The lightmap adds the dimension's ambient floor after this curve.
    constexpr float Curve(int level) {
        const float dark = 1.0f - static_cast<float>(level) / 15.0f;
        return (1.0f - dark) / (1.0f + 3.0f * dark);
    }

    // Re-encode the average brightness for the existing linearly sampled
    // lightmap. Block and sky remain separate so sunset needs no remesh.
    constexpr float Corner(int a, int b, int c, int d) {
        if (a == b && a == c && a == d)
            return static_cast<float>(a);
        const float value = (Curve(a) + Curve(b) + Curve(c) + Curve(d)) * 0.25f;
        const int low = std::clamp(static_cast<int>(60.0f * value / (1.0f + 3.0f * value)), 0, 14);
        return low + (value - Curve(low)) / (Curve(low + 1) - Curve(low));
    }
}
