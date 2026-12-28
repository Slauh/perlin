#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace perlin {
    // Sample once per second. Leave the saved slider alone and use the same
    // working radius for the publisher, CPU mesh queue and GPU draw set.
    struct StreamingMemory {
        int limit = 128;
        int high = 0, low = 0, cooldown = 0;

        static constexpr uint64_t Budget(uint64_t total) {
            return total ? std::clamp<uint64_t>(total / 3, 768ull << 20, 4ull << 30) : 4ull << 30;
        }

        void Sample(int requested, size_t uploaded, uint64_t rss, uint64_t total, bool gpuPressure) {
            const auto budget = Budget(total);
            const bool pressure = gpuPressure || rss >= budget;
            if (cooldown > 0) {
                --cooldown;
                return;
            }
            high = pressure ? high + 1 : 0;
            low = !pressure && rss && rss < budget * 3 / 4 ? low + 1 : 0;
            const int radius = std::min(requested, limit);
            if (high >= 3 && radius > 16 && uploaded >= 512) {
                // A radius of 128 requests over 51,000 columns. When streaming
                // is incomplete, base the first cut on the resident disk.
                const int resident = static_cast<int>(std::sqrt(double(uploaded) / 3.14159265));
                limit = std::max(16, std::min(radius - radius / 8, std::max(radius / 2, resident)));
                high = low = 0;
                cooldown = 12;
            } else if (low >= 45 && limit < requested) {
                limit = std::min(requested, limit + 2);
                low = 0;
            }
        }
    };
}
