#pragma once
#include "client/systems/renderer/Environment.hpp"

#include <optional>

namespace perlin {
    struct FogInput {
        int renderDistanceChunks = 12;
        int cloudRangeChunks = 128;
        glm::vec3 forward{0.0f, 0.0f, -1.0f};
        float cameraY = 64.0f;
        float minY = -64.0f;
        float voidDarknessOnsetRange = 32.0f;
        float rain = 0.0f;
        float thunder = 0.0f;
        float rainFogMultiplier = 0.0f;
        bool underwater = false;
        bool inLava = false;
        float waterVision = 0.0f;
        glm::vec3 waterFogColor{0.0196f, 0.0196f, 0.2f};
        float waterFogEndScale = 1.0f;
    };

    struct FogState {
        glm::vec4 color{0.0f};
        float environmentalStart = 0.0f;
        float environmentalEnd = 0.0f;
        float renderDistanceStart = 0.0f;
        float renderDistanceEnd = 0.0f;
        float skyEnd = 0.0f;
        float cloudEnd = 0.0f;
    };

    FogState ComputeFog(const Environment& env, const FogInput& input);

    // Blindness and darkness, which close in on the player as they do in Minecraft Java.
    struct EffectFog {
        std::optional<int> blindnessTicks; // -1 never ends
        float darkness = 0.0f;             // 0 to 1 as the effect fades in and out
        float darknessPulse = 0.0f;        // what the effect takes from every light level

        bool Active() const {
            return blindnessTicks || darkness > 0.0f;
        }
        // 1 until the last second of blindness, in which the sight returns.
        float Blindness() const;
    };

    float DarknessPulse(float darkness, double tick);
    void ApplyEffectFog(FogState& fog, const EffectFog& effects, float renderDistance);
}
