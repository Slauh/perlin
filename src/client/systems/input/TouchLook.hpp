#pragma once
#include <chrono>
#include <cstddef>
#include <vector>

namespace perlin {
    // Spreads each touch sample over the time it covers, so that a frame turns the camera by its own length.
    class TouchLook {
    public:
        using Clock = std::chrono::steady_clock;

        struct Delta {
            float x = 0, y = 0;
        };

        void add(Delta motion, Clock::time_point at) {
            const auto gap = at - lastSample;
            const bool continues = gap <= kLongestGap;
            if (continues && gap > Clock::duration::zero())
                interval += (gap - interval) / 8;
            pending.push_back({continues ? lastSample : at - interval, at, motion});
            lastSample = at;
        }

        // Shows the finger one sample late: its next position is known by then.
        Delta take(Clock::time_point now) {
            const auto shown = now - interval;
            Delta out;
            size_t finished = 0;
            for (Sample& sample : pending) {
                if (sample.end > shown) {
                    if (sample.begin < shown) {
                        const float part = std::chrono::duration<float>(shown - sample.begin) /
                                           std::chrono::duration<float>(sample.end - sample.begin);
                        const Delta motion{sample.motion.x * part, sample.motion.y * part};
                        out.x += motion.x;
                        out.y += motion.y;
                        sample.motion.x -= motion.x;
                        sample.motion.y -= motion.y;
                        sample.begin = shown;
                    }
                    break;
                }
                out.x += sample.motion.x;
                out.y += sample.motion.y;
                ++finished;
            }
            pending.erase(pending.begin(), pending.begin() + static_cast<std::ptrdiff_t>(finished));
            return out;
        }

        void clear() {
            pending.clear();
        }

    private:
        // A finger that rests sends nothing, so a longer gap is not the rate of the screen.
        static constexpr Clock::duration kLongestGap = std::chrono::milliseconds(25);

        struct Sample {
            Clock::time_point begin, end;
            Delta motion;
        };

        std::vector<Sample> pending;
        Clock::time_point lastSample{};
        Clock::duration interval = std::chrono::milliseconds(8);
    };
}
