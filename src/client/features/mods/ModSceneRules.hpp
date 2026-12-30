#pragma once
#include "client/systems/gfx/RenderContext.hpp"
#include "client/systems/renderer/Fog.hpp"
#include "perlin/abi.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

// Rules of post effects, lights, decals, waypoints and the atmosphere. No running client is needed here.
namespace perlin::mods::scene {
    inline constexpr size_t kEffectParams = 8;

    struct EffectParam {
        float usual = 0, low = 0, high = 1;
    };
    // An effect that the client has a shader for. Its place in the list is its number in mod_effect.slang.
    struct Effect {
        std::string_view name;
        std::vector<EffectParam> params;
    };

    inline const std::vector<Effect>& Effects() {
        constexpr EffectParam kUnit{0, 0, 1};
        static const std::vector<Effect> effects{
            {"grayscale", {}},
            {"sepia", {}},
            {"invert", {}},
            // Brightness, contrast, saturation, gamma.
            {"color", {{0, -1, 1}, {1, 0, 10}, {1, 0, 10}, {1, 0.05f, 20}}},
            {"tint", {{1, 0, 10}, {1, 0, 10}, {1, 0, 10}}},
            {"hue", {{90, -36000, 36000}}}, // degrees
            // Where it begins, how soft it is, and its colour.
            {"vignette", {{0.5f, 0, 2}, {0.5f, 0.001f, 2}, kUnit, kUnit, kUnit}},
            {"blur", {{6, 0, 128}}},      // pixels
            {"sharpen", {{1, 0, 10}}},    // strength
            {"pixelate", {{8, 1, 512}}},  // pixels
            {"chromatic", {{4, 0, 128}}}, // pixels at the edge
            {"grain", {{0.2f, 0, 2}}},
            {"posterize", {{6, 2, 256}}},              // levels of each colour
            {"scanlines", {{0.4f, 0, 1}, {4, 2, 64}}}, // darkness, pixels from line to line
            // Pixels to the side, pixels from wave to wave, speed.
            {"wave", {{6, 0, 256}, {80, 1, 8192}, {3, -100, 100}}},
        };
        return effects;
    }

    inline std::optional<size_t> EffectNamed(std::string_view name) {
        const auto& all = Effects();
        const auto found = std::ranges::find(all, name, &Effect::name);
        return found == all.end() ? std::nullopt : std::optional(static_cast<size_t>(found - all.begin()));
    }

    // Values that are left out are the usual ones. Nothing for a value out of its range.
    inline std::optional<std::array<float, kEffectParams>> EffectValues(size_t effect,
                                                                        std::span<const float> given) {
        const auto& params = Effects()[effect].params;
        if (given.size() > params.size())
            return std::nullopt;
        std::array<float, kEffectParams> out{};
        for (size_t i = 0; i < params.size(); ++i) {
            out[i] = i < given.size() ? given[i] : params[i].usual;
            if (!std::isfinite(out[i]) || out[i] < params[i].low || out[i] > params[i].high)
                return std::nullopt;
        }
        return out;
    }

    // From 1 down to 1 - flicker, never the same for two lights.
    inline float FlickerFactor(float flicker, uint64_t id, double seconds) {
        if (flicker <= 0)
            return 1.0f;
        const double phase = static_cast<double>(id % 1000) * 1.7;
        const double wave = std::sin(seconds * 11.0 + phase) + 0.6 * std::sin(seconds * 23.7 + phase * 2.3) +
                            0.4 * std::sin(seconds * 41.3 + phase * 3.1);
        return 1.0f - flicker * static_cast<float>(0.5 + 0.25 * wave);
    }

    struct BoxHit {
        double distance = 0;
        int face = 1;
    };
    // Down, up, north, south, west and east, as abi::Face counts them. From within the box the way is zero.
    inline std::optional<BoxHit> HitBox(const glm::dvec3& from, const glm::dvec3& dir, const glm::dvec3& lo,
                                        const glm::dvec3& hi) {
        constexpr int kLowFace[] = {4, 0, 2};
        double enter = 0, leave = std::numeric_limits<double>::infinity();
        int face = 1;
        for (int axis = 0; axis < 3; ++axis) {
            if (std::abs(dir[axis]) < 1e-12) {
                if (from[axis] < lo[axis] || from[axis] > hi[axis])
                    return std::nullopt;
                continue;
            }
            const bool forward = dir[axis] > 0;
            const double in = ((forward ? lo : hi)[axis] - from[axis]) / dir[axis];
            const double out = ((forward ? hi : lo)[axis] - from[axis]) / dir[axis];
            if (in > enter) {
                enter = in;
                face = kLowFace[axis] + (forward ? 0 : 1);
            }
            leave = std::min(leave, out);
        }
        return enter <= leave ? std::optional(BoxHit{enter, face}) : std::nullopt;
    }

    // Visits the cells along a ray in order until `visit` returns true.
    template <class Visit>
    void WalkCells(const glm::dvec3& from, const glm::dvec3& dir, double reach, Visit&& visit) {
        glm::ivec3 cell(glm::floor(from));
        glm::dvec3 next, step;
        for (int axis = 0; axis < 3; ++axis) {
            const bool still = std::abs(dir[axis]) < 1e-12;
            step[axis] = still ? std::numeric_limits<double>::infinity() : std::abs(1.0 / dir[axis]);
            next[axis] = still ? step[axis]
                               : ((dir[axis] > 0 ? cell[axis] + 1.0 : cell[axis]) - from[axis]) / dir[axis];
        }
        for (double way = 0; way <= reach;) {
            if (visit(cell))
                return;
            const int axis = next.x < next.y ? (next.x < next.z ? 0 : 2) : (next.y < next.z ? 1 : 2);
            way = next[axis];
            next[axis] += step[axis];
            cell[axis] += dir[axis] > 0 ? 1 : -1;
        }
    }

    // How a decal lies on a face: away from the block, and right and up in its picture.
    struct DecalAxes {
        glm::dvec3 out, right, up;
        int axis = 1;
    };
    inline DecalAxes AxesOf(int face, float degrees) {
        static const DecalAxes kFaces[] = {
            {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}, 1},  {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}, 1},
            {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}, 2}, {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}, 2},
            {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}, 0},  {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}, 0}};
        DecalAxes axes = kFaces[face];
        const double turn = glm::radians(static_cast<double>(degrees));
        const glm::dvec3 right = axes.right;
        axes.right = right * std::cos(turn) - axes.up * std::sin(turn);
        axes.up = right * std::sin(turn) + axes.up * std::cos(turn);
        return axes;
    }

    // The part of a flat shape inside the square from 0 to 1.
    inline std::vector<glm::dvec2> ClipToSquare(std::vector<glm::dvec2> shape) {
        for (int side = 0; side < 4; ++side) {
            const int axis = side / 2;
            const auto inside = [&](const glm::dvec2& p) {
                return side % 2 ? 1.0 - p[axis] : p[axis];
            };
            std::vector<glm::dvec2> kept;
            for (size_t i = 0; i < shape.size(); ++i) {
                const auto &a = shape[i], &b = shape[(i + 1) % shape.size()];
                const double left = inside(a), next = inside(b);
                if (left >= 0)
                    kept.push_back(a);
                if ((left < 0) != (next < 0))
                    kept.push_back(a + (b - a) * (left / (left - next)));
            }
            shape = std::move(kept);
        }
        return shape;
    }

    // How much of a waypoint is seen: it fades over the last fifth of its distance.
    inline float WaypointAlpha(double distance, float maxDistance) {
        if (maxDistance <= 0)
            return 1.0f;
        const double fade = maxDistance * 0.2;
        return static_cast<float>(std::clamp((maxDistance - distance) / fade, 0.0, 1.0));
    }

    inline bool ValidAtmosphere(const abi::AtmosphereOverride& a) {
        const auto within = [](float value, float low, float high) {
            return std::isfinite(value) && value >= low && value <= high;
        };
        return within(a.fogStart, 0, 1.0e6f) && within(a.fogEnd, 0, 1.0e6f) &&
               (a.fogEnd == 0 || a.fogEnd > a.fogStart) && within(a.sunSize, 0, 100) &&
               within(a.starBrightness, 0, 10) && within(a.cloudHeight, -4096, 4096);
    }

    // The schema has no way to leave a value out, so zero leaves everything as the game has it.
    inline void SetRgb(uint32_t argb, float* out) {
        if (argb)
            for (int i = 0; i < 3; ++i)
                out[i] = static_cast<float>((argb >> (16 - 8 * i)) & 0xFF) / 255.0f;
    }

    inline void StyleFog(const abi::AtmosphereOverride& a, FogState& fog) {
        SetRgb(a.fogColor, &fog.color.x);
        if (a.fogEnd > 0) {
            fog.environmentalStart = a.fogStart;
            fog.environmentalEnd = a.fogEnd;
        }
    }

    inline void StyleSky(const abi::AtmosphereOverride& a, SkyFrame& sky, CloudDraw& clouds) {
        SetRgb(a.skyTopColor, sky.skyColor);
        if (a.skyHorizonColor) {
            sky.ownHorizon = true;
            SetRgb(a.skyHorizonColor, sky.horizon);
        }
        SetRgb(a.sunColor, sky.sunTint);
        if (a.sunSize > 0)
            sky.sunScale = a.sunSize;
        if (a.starBrightness > 0)
            sky.starBrightness = a.starBrightness;
        if (a.cloudHeight != 0)
            clouds.height = a.cloudHeight;
    }
}
