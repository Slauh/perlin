#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace perlin::player_movement {
    // Pitch and yaw of the aim ray. The yaw runs from -270 to 90, not from -180 to 180.
    inline std::array<float, 2> InteractRotation(float yaw, float pitch) {
        constexpr float radians = std::numbers::pi_v<float> / 180.0f;
        constexpr float steps = 65536.0f / (2.0f * std::numbers::pi_v<float>);
        // The game reads sines from a table of 65536 steps.
        const auto sine = [](float step) {
            const auto index = static_cast<uint16_t>(static_cast<int32_t>(step));
            return static_cast<float>(std::sin(index * (2.0 * std::numbers::pi / 65536.0)));
        };
        const float turn = (yaw * -radians - std::numbers::pi_v<float>)*steps;
        const float tilt = pitch * -radians * steps;
        const float level = -sine(tilt + 16384.0f);
        const float x = sine(turn) * level, y = sine(tilt), z = sine(turn + 16384.0f) * level;
        return {std::atan2(y, std::sqrt(x * x + z * z)) / -radians, std::atan2(z, x) / radians - 90.0f};
    }
}
