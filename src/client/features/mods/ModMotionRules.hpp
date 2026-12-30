#pragma once
#include "client/systems/camera/CameraEffects.hpp"
#include "client/systems/multiplayer/CameraEasing.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

// Camera paths and shakes of plugins, without a running client.
namespace perlin::mods {
    // The number of a curve; its names are those of the camera command. Empty is linear.
    inline std::optional<int> EaseNamed(std::string_view name) {
        if (name.empty() || name == "linear")
            return 0;
        if (name == "ease_in")
            name = "in_quad";
        else if (name == "ease_out")
            name = "out_quad";
        else if (name == "ease_in_out")
            name = "in_out_quad";
        const int found = CameraEaseIndex(name);
        return found ? std::optional(found) : std::nullopt;
    }

    struct PathFrame {
        double seconds = 0;
        glm::dvec3 position{0.0};
        float yaw = 0, pitch = 0, roll = 0;
        float fov = 0; // zero keeps that of the player
        int ease = 0;  // on the way to the next frame
    };

    // Where the camera is after some time. Nothing once the path is over. Turns go the short way round.
    inline std::optional<PathFrame> PathAt(const std::vector<PathFrame>& frames, double seconds, bool loop,
                                           float playerFov) {
        if (frames.empty())
            return std::nullopt;
        const double length = frames.back().seconds;
        if (seconds > length) {
            if (!loop)
                return std::nullopt;
            if (length > 0)
                seconds = std::fmod(seconds, length);
        }
        const auto next = std::ranges::upper_bound(frames, seconds, {}, &PathFrame::seconds);
        if (next == frames.begin())
            return frames.front();
        const PathFrame& a = *(next - 1);
        if (next == frames.end())
            return a;
        const PathFrame& b = *next;
        const float t = CameraEffects::EaseValue(
            a.ease, static_cast<float>((seconds - a.seconds) / (b.seconds - a.seconds)));
        const auto turn = [t](float from, float to) {
            return from + std::remainder(to - from, 360.0f) * t;
        };
        PathFrame out;
        out.seconds = seconds;
        out.position = a.position + (b.position - a.position) * static_cast<double>(t);
        out.yaw = turn(a.yaw, b.yaw);
        out.pitch = std::clamp(a.pitch + (b.pitch - a.pitch) * t, -90.0f, 90.0f);
        out.roll = turn(a.roll, b.roll);
        if (a.fov > 0 || b.fov > 0) {
            const float from = a.fov > 0 ? a.fov : playerFov, to = b.fov > 0 ? b.fov : playerFov;
            out.fov = std::clamp(from + (to - from) * t, 1.0f, 170.0f);
        }
        return out;
    }

    // Pitch, yaw and roll of a shake in degrees. It starts at `intensity` and dies away.
    inline glm::vec3 ShakeAt(float intensity, double seconds, double duration, float frequency) {
        if (seconds < 0 || seconds >= duration)
            return glm::vec3(0.0f);
        const double rest = 1.0 - seconds / duration, turn = 2.0 * std::numbers::pi * frequency * seconds;
        const float strength = intensity * static_cast<float>(rest * rest);
        const auto wave = [turn](double speed, double start) {
            return static_cast<float>(std::sin(turn * speed + start) * 0.7 +
                                      std::sin(turn * speed * 1.9 + start * 2.3) * 0.3);
        };
        return glm::vec3(wave(1.0, 1.3), wave(0.87, 4.1), wave(0.71, 2.6) * 0.5f) * strength;
    }
}
