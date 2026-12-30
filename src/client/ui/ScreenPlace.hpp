#pragma once
#include "client/ui/draw/Affine.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <optional>
#include <string_view>

// Where plugins put the open screen, and how they let it come and go.
namespace perlin::ui {
    struct ScreenPlace {
        float alpha = 1, scale = 1, dx = 0, dy = 0;
        float backdrop = 1; // opacity of the darkening that the screen has itself
        float dim = -1;     // darkening instead of that one, when it is not negative
        bool operator==(const ScreenPlace&) const = default;

        // From the middle of the screen, in GUI pixels.
        draw::Affine Transform(float guiW, float guiH) const {
            const float x = guiW / 2, y = guiH / 2;
            return {scale, 0, 0, scale, x - x * scale + dx, y - y * scale + dy};
        }
        // Both together: this one stands inside the other one.
        ScreenPlace Within(const ScreenPlace& outer) const {
            return {alpha * outer.alpha,         scale * outer.scale,       dx * outer.scale + outer.dx,
                    dy * outer.scale + outer.dy, backdrop * outer.backdrop, outer.dim >= 0 ? outer.dim : dim};
        }
    };

    constexpr std::array<std::string_view, 6> kScreenEasings{"smooth", "linear", "sine",
                                                             "cubic",  "quint",  "out"};

    inline float EaseScreen(std::string_view easing, float t) {
        t = std::clamp(t, 0.0f, 1.0f);
        if (easing == "linear")
            return t;
        if (easing == "sine")
            return (1 - std::cos(3.14159265f * t)) / 2;
        if (easing == "cubic")
            return t < 0.5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.0f) / 2;
        if (easing == "quint")
            return t < 0.5f ? 16 * std::pow(t, 5.0f) : 1 - std::pow(-2 * t + 2, 5.0f) / 2;
        if (easing == "out")
            return 1 - std::pow(1 - t, 3.0f);
        return t * t * (3 - 2 * t);
    }

    struct ScreenMotion {
        std::chrono::milliseconds open{0}, close{0};
        bool fade = true, fadeBackground = true;
        float scaleFrom = 1, offsetX = 0, offsetY = 0;
        std::string_view easing = kScreenEasings[0];

        // `shown` goes from 0, outside, to 1, in place.
        ScreenPlace At(float shown) const {
            const float e = EaseScreen(easing, shown);
            return {.alpha = fade ? e : 1,
                    .scale = scaleFrom + (1 - scaleFrom) * e,
                    .dx = offsetX * (1 - e),
                    .dy = offsetY * (1 - e),
                    .backdrop = fadeBackground ? e : 1};
        }
    };

    // The way of a screen in or out. One that replaces another one goes on from where that one was.
    class ScreenTravel {
    public:
        using TimePoint = std::chrono::steady_clock::time_point;
        void Open(const std::optional<ScreenMotion>& next, TimePoint now) {
            from = motion ? Shown(now) : 0.0f;
            motion = next && next->open.count() + next->close.count() > 0 ? next : std::nullopt;
            opening = true;
            since = now;
        }
        // How long the screen stays after it closed.
        std::chrono::milliseconds Close(TimePoint now) {
            if (!motion)
                return {};
            from = Shown(now);
            opening = false;
            since = now;
            return motion->close;
        }
        void Stop() {
            motion.reset();
        }
        bool Set() const {
            return motion.has_value();
        }
        float Shown(TimePoint now) const {
            const auto length = opening ? motion->open : motion->close;
            if (length.count() <= 0)
                return opening ? 1.0f : 0.0f;
            const float passed =
                std::chrono::duration<float>(now - since) / std::chrono::duration<float>(length);
            return std::clamp(opening ? from + passed : from - passed, 0.0f, 1.0f);
        }
        ScreenPlace Place(TimePoint now) const {
            return motion ? motion->At(Shown(now)) : ScreenPlace{};
        }

    private:
        std::optional<ScreenMotion> motion;
        bool opening = false;
        float from = 0;
        TimePoint since{};
    };

    // Asked when a screen opens.
    using ScreenMotionSource = std::function<std::optional<ScreenMotion>()>;
    inline ScreenMotionSource& ScreenMotions() {
        static ScreenMotionSource source;
        return source;
    }
}
