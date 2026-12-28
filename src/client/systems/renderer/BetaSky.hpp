#pragma once
#include "client/systems/renderer/Environment.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace perlin {
    struct BetaSky {
        float angle, daylight, skylight, stars;

        // Match the reference's 16-bit phase index without allocating the
        // entire sine table in the renderer for two samples per frame.
        static float Sine(float angle, bool cosine = false) {
            const int index = int(angle * 10430.378f + (cosine ? 16384.0f : 0.0f)) & 65535;
            return float(std::sin(index * std::numbers::pi / 32768.0));
        }

        static BetaSky Sample(double ticks, float rain, float thunder) {
            constexpr float pi = std::numbers::pi_v<float>;
            float phase = float(std::fmod(ticks, 24000.0)) / 24000.0f - 0.25f;
            phase -= std::floor(phase);
            const float smooth = 1.0f - float((std::cos(phase * std::numbers::pi) + 1.0) * 0.5);
            const float angle = (phase + (smooth - phase) / 3.0f) * (2.0f * pi);
            const float sun = Sine(angle, true);
            const float day = std::clamp(2.0f * sun + 0.5f, 0.0f, 1.0f);
            const float stars = std::clamp(1.0f - (2.0f * sun + 0.75f), 0.0f, 1.0f);
            const float light = day * (1.0f - rain * 0.3125f) * (1.0f - thunder * 0.3125f);
            return {angle, day, light, stars * stars * 0.5f};
        }

        // Beta's HSB sky palette spans just the cyan-blue and blue-violet
        // sectors. Quantize to the same eight-bit RGB values as the client.
        static glm::vec3 Color(float temperature) {
            const float t = std::clamp(temperature / 3.0f, -1.0f, 1.0f);
            const float hue = (0.62222224f - t * 0.05f) * 6.0f;
            const float saturation = 0.5f + t * 0.1f;
            const float low = 1.0f - saturation;
            const auto color = hue < 4.0f ? glm::vec3(low, 1.0f - saturation * (hue - 3.0f), 1.0f)
                                          : glm::vec3(low + saturation * (hue - 4.0f), low, 1.0f);
            return glm::floor(color * 255.0f + 0.5f) / 255.0f;
        }

        void Apply(Environment& env, float rain, float thunder, float temperature) const {
            env.skyColor = Color(temperature) * daylight;
            const auto gray = [&env](float factor) {
                return glm::vec3(glm::dot(env.skyColor, glm::vec3(0.3f, 0.59f, 0.11f)) * factor);
            };
            env.skyColor = glm::mix(env.skyColor, gray(0.6f), rain * 0.75f);
            env.skyColor = glm::mix(env.skyColor, gray(0.2f), thunder * 0.75f);
            env.starAngle = env.sunAngle = angle;
            env.moonAngle = angle + std::numbers::pi_v<float>;
            env.moonPhase = 0;
            env.starBrightness = stars * (1.0f - rain);
            env.cloudHeight = 108.0f;
            const float grayCloud = 1.0f - 0.4f * rain * 0.95f;
            const float rg = daylight * 0.9f + 0.1f;
            glm::vec3 cloud = glm::vec3(rg, rg, daylight * 0.85f + 0.15f) * grayCloud;
            const float stormCloud = glm::dot(cloud, glm::vec3(0.3f, 0.59f, 0.11f)) * 0.2f;
            env.cloudColor = glm::vec4(glm::mix(cloud, glm::vec3(stormCloud), thunder * 0.95f), 1.0f);
            env.fogColor = glm::vec3(0.7529412f, 0.84705883f, 1.0f) *
                           glm::vec3(daylight * 0.94f + 0.06f, daylight * 0.94f + 0.06f,
                                     daylight * 0.91f + 0.09f);
            env.fogColor *= glm::vec3(1.0f - rain * 0.5f, 1.0f - rain * 0.5f, 1.0f - rain * 0.4f) *
                            (1.0f - thunder * 0.5f);
            const float sun = Sine(angle, true);
            env.sunriseColor = glm::vec4(0.0f);
            if (std::abs(sun) <= 0.4f) {
                const float t = sun / 0.8f + 0.5f;
                const float alpha = 1.0f - (1.0f - Sine(t * std::numbers::pi_v<float>)) * 0.99f;
                env.sunriseColor = {0.7f + 0.3f * t, 0.2f + t * t * 0.7f, 0.2f, alpha * alpha};
            }
        }
    };
}
