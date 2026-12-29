#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace perlin::diagnostics {
    // Resolved once on the main thread, before any renderer or game workers start.
    enum class ProfileMode { Inherit, Normal, Views };
    struct ProfileRequest {
        ProfileMode mode = ProfileMode::Inherit;
        std::optional<double> statsSeconds;
    };
    struct ProfileEnvironment {
        bool profile = false;
        bool views = false;
        std::optional<std::string> stats;
    };
    struct ProfileSettings {
        bool enabled = false;
        bool views = false;
        double statsSeconds = 0;
        bool invalidStatsEnv = false;
    };

    inline constexpr double kDefaultFrameStatsSeconds = 5.0;

    inline std::optional<double> ParseStatsSeconds(const char* text) {
        if (!text || !*text)
            return {};
        char* end = nullptr;
        const double value = std::strtod(text, &end);
        constexpr double minimumSeconds = 1.0;
        constexpr double maximumSeconds = 300.0;
        if (end == text || *end || !std::isfinite(value) || value < minimumSeconds || value > maximumSeconds)
            return {};
        return value;
    }

    enum class ProfileArgResult { Unhandled, Consumed, Invalid };
    inline ProfileArgResult ParseProfileArg(ProfileRequest& request, int& i, int argc, char* const* argv) {
        const std::string_view arg(argv[i]);
        if (arg == "--profile" || arg == "--profile-views") {
            request.mode = arg == "--profile" ? ProfileMode::Normal : ProfileMode::Views;
            return ProfileArgResult::Consumed;
        }
        if (arg == "--frame-stats") {
            if (i + 1 >= argc)
                return ProfileArgResult::Invalid;
            auto seconds = ParseStatsSeconds(argv[i + 1]);
            if (!seconds)
                return ProfileArgResult::Invalid;
            request.statsSeconds = *seconds;
            ++i;
            return ProfileArgResult::Consumed;
        }
        return ProfileArgResult::Unhandled;
    }

    inline ProfileSettings ResolveProfileSettings(const ProfileRequest& request,
                                                  const ProfileEnvironment& env) {
        ProfileSettings result;
        result.views = request.mode == ProfileMode::Inherit ? env.views : request.mode == ProfileMode::Views;
        result.enabled = env.profile || result.views || request.mode != ProfileMode::Inherit;
        if (request.statsSeconds) {
            result.statsSeconds = *request.statsSeconds;
        } else if (env.stats) {
            auto seconds = ParseStatsSeconds(env.stats->c_str());
            result.invalidStatsEnv = !seconds;
            result.statsSeconds = seconds.value_or(kDefaultFrameStatsSeconds);
        } else if (result.enabled) {
            // A single --profile or PERLIN_PROFILE flag produces both work timings and paced FPS.
            result.statsSeconds = kDefaultFrameStatsSeconds;
        }
        return result;
    }

    inline ProfileEnvironment ReadCrtProfileEnvironment() {
        ProfileEnvironment env;
        env.profile = std::getenv("PERLIN_PROFILE") != nullptr;
        env.views = std::getenv("PERLIN_PROFILE_VIEWS") != nullptr;
        if (const char* stats = std::getenv("PERLIN_FRAME_STATS"))
            env.stats = stats;
        return env;
    }

    inline ProfileSettings& ProfileStorage() {
        static ProfileSettings settings = ResolveProfileSettings({}, ReadCrtProfileEnvironment());
        return settings;
    }

    inline void ConfigureProfile(const ProfileRequest& request, const ProfileEnvironment& environment) {
        ProfileStorage() = ResolveProfileSettings(request, environment);
    }

    // Startup settings stay immutable. Publish UI overrides together for recording workers.
    inline std::atomic<unsigned> developerFlags{0};
    inline void SetDeveloperProfile(bool profile, bool views, bool stats, bool markers,
                                    int seconds = 5) {
        developerFlags.store(unsigned(profile) | (unsigned(views) << 1) | (unsigned(stats) << 2) |
                                 (unsigned(markers) << 3) | (unsigned(std::clamp(seconds, 1, 300)) << 4),
                             std::memory_order_relaxed);
    }

    inline bool GpuMarkers() {
        return (developerFlags.load(std::memory_order_relaxed) & 8u) != 0;
    }

    inline ProfileSettings Profile() {
        auto settings = ProfileStorage();
        const unsigned flags = developerFlags.load(std::memory_order_relaxed);
        settings.views |= (flags & 2u) != 0;
        settings.enabled |= (flags & 3u) != 0;
        if ((flags & 7u) && !settings.statsSeconds)
            settings.statsSeconds = static_cast<double>(flags >> 4);
        return settings;
    }

    void ConfigureLaunchProfiling(const ProfileRequest& request);
}
