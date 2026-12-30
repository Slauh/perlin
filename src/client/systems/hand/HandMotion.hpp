#pragma once
#include "client/systems/hand/PoseMath.hpp"

#include <algorithm>
#include <cmath>

namespace perlin::hand {
    inline constexpr float kHandFovDegrees = 70.0f;

    // Skin pixels relative to the shoulder pivot, with Y pointing towards the hand.
    struct ArmBox {
        glm::vec3 lo, hi;
        static constexpr float kSleeve = 0.25f;

        static ArmBox For(bool right, bool slim) {
            const float width = slim ? 3.0f : 4.0f;
            const float x = right ? 1.0f - width : -1.0f;
            return {{x, -2.0f, -2.0f}, {x + width, 10.0f, 2.0f}};
        }

        // The empty arm ends at the shoulder. Keep that cut below the bottom of the view
        // after swing, camera sway and user offsets. A single translation keeps the skin rigid.
        float ShoulderDrop(const glm::mat4& arm) const {
            const float slope = std::tan(glm::radians(kHandFovDegrees * 0.5f));
            // In view space the bottom plane is y - z * slope = 0. Project its normal
            // into model space to find the highest corner of each cap without dividing by depth.
            const glm::vec4 bottom = glm::vec4(0, 1, -slope, 0) * arm;
            const float cap = bottom.w + bottom.y * lo.y + std::max(bottom.x * lo.x, bottom.x * hi.x) +
                              std::abs(bottom.z) * hi.z;
            const float sleeve = cap + kSleeve * (std::abs(bottom.x) + std::abs(bottom.z) - bottom.y);
            return std::max({0.0f, cap, sleeve});
        }
    };

    // The Bedrock hand trails the turning camera on a damped spring.
    class TurnSway {
    public:
        // `look` is pitch and yaw in degrees.
        void turn(glm::vec2 look, float seconds) {
            if (!seen) {
                seen = true;
                lastLook = look;
            }
            if (!(seconds > 0.0f)) {
                return;
            }
            seconds = std::min(seconds, 0.2f);
            glm::vec2 turned = look - lastLook;
            turned.y = std::remainder(turned.y, 360.0f);
            lastLook = look;
            speed =
                glm::clamp(glm::mix(turned / seconds, speed, std::pow(0.8f, seconds * 60.0f)), -50.0f, 50.0f);
            while (seconds > 0.0f) {
                const float step = std::min(seconds, 1.0f / 120.0f);
                seconds -= step;
                velocity += (90.0f * speed - 900.0f * offset - 42.0f * velocity) * step;
                offset += velocity * step;
            }
        }
        glm::mat4 view(float strength = 1.0f) const {
            return Rx(offset.x * strength) * Ry(offset.y * strength);
        }

    private:
        bool seen = false;
        glm::vec2 lastLook{0.0f}, speed{0.0f}, offset{0.0f}, velocity{0.0f};
    };

    // How far the steps move the Bedrock arm.
    class StepStrength {
    public:
        // `walkSpeed` is in blocks per tick, 0 off the ground.
        void follow(float walkSpeed, float seconds) {
            if (seconds > 0.0f) {
                strength = std::lerp(std::min(walkSpeed, 0.1f), strength, std::pow(0.98f, seconds * 60.0f));
            }
        }
        float value() const {
            return strength;
        }

    private:
        float strength = 0.0f;
    };
}
