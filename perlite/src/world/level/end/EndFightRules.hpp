#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <random>

namespace perlin::server::theend {
    inline std::array<int, 20> gatewayOrder(int64_t seed) {
        std::mt19937 rng(static_cast<uint32_t>(seed));
        std::array<int, 20> order{};
        for (unsigned i = 1; i < order.size(); ++i) {
            const auto slot = rng() % (i + 1);
            order[i] = order[slot];
            order[slot] = static_cast<int>(i);
        }
        return order;
    }

    inline std::array<int, 2> gatewayPosition(int index) {
        const float angle = 2.0f * (static_cast<float>(index) * 0.15707964f - 3.1415927f);
        return {static_cast<int>(96.0f * std::cos(angle)), static_cast<int>(96.0f * std::sin(angle))};
    }

    enum class RitualAction { Wait, AimSky, Growl, AimPillar, Blast, Build, Finish };
    constexpr int pillarStart = 101;
    constexpr int finalStart = pillarStart + 10 * 40 + 1;
    constexpr int ritualEnd = finalStart + 100;

    constexpr RitualAction ritualAction(int tick) {
        if (tick == 0 || tick == finalStart)
            return RitualAction::AimSky;
        if (tick < pillarStart)
            return ((tick >= 50 && tick <= 52) || tick >= 95) ? RitualAction::Growl : RitualAction::Wait;
        if (tick >= ritualEnd)
            return RitualAction::Finish;
        if (tick > finalStart)
            return tick <= finalStart + 4 || tick >= finalStart + 80 ? RitualAction::Growl : RitualAction::Wait;
        if (tick == finalStart - 1)
            return RitualAction::Wait;
        switch ((tick - pillarStart) % 40) {
        case 0: return RitualAction::AimPillar;
        case 38: return RitualAction::Blast;
        case 39: return RitualAction::Build;
        default: return RitualAction::Wait;
        }
    }

    constexpr int dragonXp(int tick, bool repeat) {
        if (tick <= 150 || tick > 200 || tick % 5 != 0)
            return 0;
        return (repeat ? 500 : 12000) * (tick == 200 ? 28 : 8) / 100;
    }
}
