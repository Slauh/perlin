#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <string_view>

namespace perlin::replay {
    // What the length of a slider stands for.
    struct SliderScale {
        double low = 0, high = 1;
        double step = 0.01, fineStep = 0.001;
        bool logarithmic = false;

        double Fraction(double value) const {
            const double part = logarithmic ? std::log(std::max(value, low) / low) / std::log(high / low)
                                            : (value - low) / (high - low);
            return std::clamp(part, 0.0, 1.0);
        }
        double Value(double fraction, bool fine) const {
            if (fraction <= 0 || fraction >= 1)
                return fraction <= 0 ? low : high;
            const double value =
                logarithmic ? low * std::pow(high / low, fraction) : low + (high - low) * fraction;
            const double unit = fine ? fineStep : step;
            return std::clamp(std::round(value / unit) * unit, low, high);
        }
    };

    inline constexpr std::array<float, 14> kSpeedLadder = {0.05f, 0.1f, 0.25f, 0.5f,  0.75f, 1.0f,  1.5f,
                                                           2.0f,  4.0f, 8.0f,  16.0f, 32.0f, 64.0f, 100.0f};
    inline double SpeedFraction(float speed) {
        const auto nearest = std::ranges::min_element(kSpeedLadder, {}, [&](float step) {
            return std::abs(step - speed);
        });
        return static_cast<double>(nearest - kSpeedLadder.begin()) / (kSpeedLadder.size() - 1);
    }
    inline float SpeedAtFraction(double fraction) {
        return kSpeedLadder[static_cast<size_t>(
            std::lround(std::clamp(fraction, 0.0, 1.0) * (kSpeedLadder.size() - 1)))];
    }

    // A zoom of 1 is the usual view of the game.
    inline constexpr double kUsualHalfView = 35 * std::numbers::pi / 180;
    inline double ZoomOf(double fov) {
        return std::tan(kUsualHalfView) / std::tan(fov * std::numbers::pi / 360);
    }
    inline float FovOf(double zoom) {
        return static_cast<float>(std::atan(std::tan(kUsualHalfView) / zoom) * 360 / std::numbers::pi);
    }

    inline SliderScale ScaleOf(std::string_view id) {
        if (id == "s_zoom")
            return {0.125, 8, 0.05, 0.01, true};
        if (id == "s_distance")
            return {1, 64, 0.5, 0.1, true};
        if (id == "s_height")
            return {-32, 32, 0.5, 0.1};
        if (id == "s_turn")
            return {-720, 720, 15, 1};
        if (id == "s_roll")
            return {-180, 180, 5, 1};
        if (id == "d_time")
            return {0, 23990, 250, 10};
        if (id == "c_volume")
            return {0, 2, 0.05, 0.01};
        if (id == "x_size")
            return {0.03, 0.3, 0.01, 0.002};
        if (id == "v_fogdist")
            return {4, 16384, 4, 1, true};
        return {0, 1, 0.01, 0.002}; // a part of the picture
    }
}
