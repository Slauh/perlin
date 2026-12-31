#pragma once
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <map>
#include <mutex>
#include <vector>

namespace perlin::platform {
    // The movements of the fingers with the time at which the screen measured them. Android passes them to
    // the activity, often several at once, and SDL keeps only the last place and the time of its arrival.
    class TouchTimes {
    public:
        using Clock = std::chrono::steady_clock;
        struct Sample {
            float x = 0, y = 0, dx = 0, dy = 0; // parts of the screen
            Clock::time_point time;
        };

        // The thread of the activity.
        void Moved(int64_t finger, float x, float y, std::chrono::nanoseconds time) {
            std::lock_guard lock(mutex);
            constexpr size_t most = 256;
            auto& waiting = fingers[finger].waiting;
            if (waiting.size() < most)
                waiting.push_back(
                    {x, y, 0, 0, Clock::time_point(std::chrono::duration_cast<Clock::duration>(time))});
        }

        // The thread that handles the events of SDL.
        void Start(int64_t finger, float x, float y) {
            std::lock_guard lock(mutex);
            fingers[finger].x = x;
            fingers[finger].y = y;
        }
        void End(int64_t finger) {
            std::lock_guard lock(mutex);
            fingers.erase(finger);
        }
        // The movements up to the place that SDL reports, or none when they do not lead there. Later ones
        // can wait here already, even those of the next touch.
        std::vector<Sample> Take(int64_t finger, float x, float y) {
            constexpr float same = 1e-4f;
            std::lock_guard lock(mutex);
            Finger& from = fingers[finger];
            const auto last = std::ranges::find_if(from.waiting, [&](const Sample& sample) {
                return std::abs(sample.x - x) < same && std::abs(sample.y - y) < same;
            });
            std::vector<Sample> out;
            if (last != from.waiting.end()) {
                out.assign(from.waiting.begin(), last + 1);
                from.waiting.erase(from.waiting.begin(), last + 1);
            } else
                from.waiting.clear();
            for (Sample& sample : out) {
                sample.dx = sample.x - from.x;
                sample.dy = sample.y - from.y;
                from.x = sample.x;
                from.y = sample.y;
            }
            from.x = x;
            from.y = y;
            return out;
        }

    private:
        struct Finger {
            float x = 0, y = 0;
            std::vector<Sample> waiting;
        };
        std::mutex mutex;
        std::map<int64_t, Finger> fingers;
    };
}
