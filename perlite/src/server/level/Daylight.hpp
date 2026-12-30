#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace perlin::server {
    struct Daylight {
        float radians;
        int darkening;

        static Daylight at(int64_t time, bool cycling, bool rain, bool thunder) {
            constexpr float pi = std::numbers::pi_v<float>;
            const int64_t ticks = (time % 24000 + 42000 + int(cycling)) % 24000;
            const float phase = float(ticks) / 24000.f;
            const float eased = (1.f - std::cos(pi * phase)) * .5f;
            const float angle = (phase + (eased - phase) / 3.f) * (2.f * pi);
            float brightness = std::clamp(2.f * std::cos(angle) + .5f, 0.f, 1.f);
            if (rain)
                brightness *= 11.f / 16.f;
            if (thunder)
                brightness *= 11.f / 16.f;
            return {angle, int(11.f * (1.f - brightness))};
        }

        int power(int sky, bool inverted) const {
            const int light = sky - darkening;
            if (inverted)
                return std::clamp(15 - light, 0, 15);
            constexpr float pi = std::numbers::pi_v<float>;
            const float noon = radians < pi ? 0.f : 2.f * pi;
            const float factor = std::cos(radians + (noon - radians) * .2f);
            return std::clamp(int(std::round(std::max(0, light) * factor)), 0, 15);
        }
    };
}
