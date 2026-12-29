#pragma once
#include "client/systems/config/UiMotion.hpp"
#include <chrono>
#include <numbers>

namespace perlin::motion {
    inline float Unit(float t) {
        return std::clamp(t, 0.f, 1.f);
    }
    inline float Ease(float t, int curve) {
        t = Unit(t);
        if (t == 0 || t == 1)
            return t;
        const float r = 1 - t;
        switch (curve) {
        case 1: return t * t * (3 - 2 * t);
        case 2: return 1 - r * r * r;
        case 3: return 1 - r * r * r * r;
        case 4: return std::sin(t * std::numbers::pi_v<float> / 2);
        case 5: return t * t * t;
        case 6: return 1 - std::cos(t * std::numbers::pi_v<float> / 2);
        case 7: return (1 - std::exp2(-9 * t)) / (1 - 1.f / 512);
        case 8: return t * t * t * (10 - 15 * t + 6 * t * t);
        default: return t;
        }
    }

    // Animate only the highlight. Gameplay always uses the actual selected slot.
    struct Selection {
        int target = -1;
        float from = 0;
        double start = 0;
        float Sample(int selected, double nowMs, const HudEffects& settings, bool active) {
            if (!active || target < 0) {
                target = active ? selected : -1;
                from = float(selected);
                start = nowMs;
                return from;
            }
            const float t = Unit(float(nowMs - start) / settings.travel);
            const float shown = std::lerp(from, float(target), Ease(t, settings.curve));
            if (selected != target) {
                from = shown;
                target = selected;
                start = nowMs;
            }
            return shown;
        }
    };

    struct TextSlide {
        unsigned int serial = 0;
        bool visible = false;
        double start = 0;
        float Sample(unsigned int id, double nowMs, float alpha, const HudEffects& settings, bool active) {
            if (!active || alpha <= 0) {
                visible = false;
                return 0;
            }
            if (!visible || id != serial) {
                visible = true;
                serial = id;
                start = nowMs;
            }
            const float t = Unit(float(nowMs - start) / settings.duration);
            const float tail = 1 - Unit(alpha);
            return settings.distance * (1 - Ease(t, 2)) - settings.exitDistance * tail * tail;
        }
    };

    struct ChatPose {
        float x = 0, y = 0, scale = 1, alpha = 1, reveal = 1, push = 1;
    };

    inline ChatPose Message(const Chat& chat, float age, bool rapid, int depth) {
        const auto& v = chat.values;
        ChatPose p;
        if (age >= std::max({v[Slide] + v[TextDelay], v[Push], v[FadeIn] + v[TextDelay]}) &&
            age < v[Lifetime] * 1000 - v[Exit]) {
            p.alpha = std::lerp(1.f, v[Older] * .01f, Unit(float(depth) / std::max(1, v[Rows] - 1)));
            return p;
        }
        if (age < 0) {
            p.push = p.alpha = 0;
            return p;
        }
        const float rate = rapid ? 1 - v[Speedup] * .01f : 1.f;
        const auto progress = [&](Field field, int delay = 0) {
            if (age < delay)
                return 0.f;
            return v[field] ? Unit((age - delay) / (rate * v[field])) : 1.f;
        };
        const float t = progress(Slide, v[TextDelay]);
        const float remaining = 1 - Ease(t, v[ArrivalCurve]);
        p.push = chat.push ? Ease(progress(Push), v[PushCurve]) : 1.f;
        const float life = v[Lifetime] * 1000.f;
        const float u = v[Exit] ? Unit(1 - (life - age) / v[Exit]) : 0.f;
        const float out = Ease(u, v[ExitCurve]);
        const float settle = t == 1 ? 0 : std::sin(t * std::numbers::pi_v<float>);
        const float direction = float((v[FromX] > 0) - (v[FromX] < 0));
        p.x = v[FromX] * remaining + v[MoveX] * out - direction * v[Settle] * settle * settle;
        p.y = v[FromY] * remaining + v[MoveY] * out + v[Arc] * std::sin(u * std::numbers::pi_v<float>);
        p.scale = 1 + .01f * ((v[StartSize] - 100) * remaining + (v[EndSize] - 100) * out);
        const float fade = Ease(progress(FadeIn, v[TextDelay]), v[AlphaCurve]);
        const float tail = Ease((100 * u - v[FadeStart]) / std::max(1, 100 - v[FadeStart]), v[AlphaCurve]);
        const float old = Unit(float(depth) / std::max(1, v[Rows] - 1));
        p.alpha = std::lerp(v[StartAlpha] * .01f, 1.f, fade) * std::lerp(1.f, v[EndAlpha] * .01f, tail) *
                  std::lerp(1.f, v[Older] * .01f, old);
        if (age >= life)
            p.alpha = 0;
        p.reveal = (1 - .01f * v[Reveal] * remaining) * (1 - .01f * v[Wipe] * out);
        return p;
    }

    struct Pose {
        float scale = 1, x = 0, y = 0, alpha = 1, dim = 1;
        void Transform(float& px, float& py, float& units, int* clip) const {
            px = px * scale + x;
            py = py * scale + y;
            units *= scale;
            const int right = int(std::lround((clip[0] + clip[2]) * scale + x));
            const int bottom = int(std::lround((clip[1] + clip[3]) * scale + y));
            clip[0] = int(std::lround(clip[0] * scale + x));
            clip[1] = int(std::lround(clip[1] * scale + y));
            clip[2] = right - clip[0];
            clip[3] = bottom - clip[1];
        }
    };

    // Offsets are expressed in GUI units until submission. A reversal starts at the last displayed pose.
    struct Transition {
        using Clock = std::chrono::steady_clock;
        Panel config{};
        Pose from{};
        Clock::time_point since{};
        bool opening = true, pending = true;

        Pose Endpoint(bool open) const {
            const auto& v = config.values;
            if (config.style == 3)
                return {1, 0, 0, 0, 0};
            return {v[open ? StartScale : EndScale] * .01f, float(v[OffsetX]), float(v[OffsetY]), 0, 0};
        }
        void Open(const Panel& panel, const Pose* current = nullptr) {
            config = panel;
            opening = pending = true;
            from = current ? *current : Endpoint(true);
        }
        void Close(Clock::time_point now, Pose current) {
            opening = pending = false;
            since = now;
            from = current;
        }
        Pose Sample(Clock::time_point now) {
            if (pending) {
                since = now;
                pending = false;
            }
            const auto& v = config.values;
            const float t = Unit(std::chrono::duration<float, std::milli>(now - since).count() /
                                 v[opening ? OpenTime : CloseTime]);
            const Pose to = opening ? Pose{} : Endpoint(false);
            if (t >= 1)
                return to;
            float q = t, opacity = t;
            const float peak = v[Overshoot] * .005f;
            if (config.style != 3 && opening) {
                const float a = 1 - std::pow(1 - Unit(t / .64f), v[OpenEase] * .01f);
                const float settle = .5f * (1 - std::cos(Unit((t - .64f) / .36f) * std::numbers::pi_v<float>));
                q = a + peak * (a - settle) / std::max(.25f, 1 - from.scale);
                opacity = Unit(t / .075f);
            } else if (config.style != 3) {
                const float d = config.lift ? Unit((t - .16f) / .84f) : t;
                const float lift = config.lift ? std::sin(Unit(t / .32f) * std::numbers::pi_v<float>) : 0;
                q = std::pow(d, v[CloseEase] * .01f) - std::min(.022f, peak * .8f) * lift * lift;
                opacity = Unit((t - .77f) / .23f);
            }
            return {std::lerp(from.scale, to.scale, q), std::lerp(from.x, to.x, q),
                    std::lerp(from.y, to.y, q), std::lerp(from.alpha, to.alpha, opacity),
                    std::lerp(from.dim, to.dim, Unit(q))};
        }
    };
}
