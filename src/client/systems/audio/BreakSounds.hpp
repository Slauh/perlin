#pragma once
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>

namespace perlin::audio {
    // One prediction can be echoed both by a destroy-particle packet and a level sound.
    // Keep several cells so fast mining does not overwrite an outstanding prediction.
    class BreakSounds {
        using Clock = std::chrono::steady_clock;
        struct Entry {
            double x{}, y{}, z{};
            Clock::time_point until{};
        };
        std::array<Entry, 32> recent{};
        size_t cursor = 0;

    public:
        void Played(double x, double y, double z, bool local, Clock::time_point now = Clock::now()) {
            recent[cursor] = {std::floor(x), std::floor(y), std::floor(z),
                              now + std::chrono::milliseconds(local ? 800 : 90)};
            cursor = (cursor + 1) % recent.size();
        }

        bool Echo(double x, double y, double z, Clock::time_point now = Clock::now()) const {
            for (const auto& e : recent)
                if (now < e.until && e.x == std::floor(x) && e.y == std::floor(y) && e.z == std::floor(z))
                    return true;
            return false;
        }
    };
}
