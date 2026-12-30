#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>
#include <cstdint>
#include <span>

namespace perlin::gpu {
    // Squared distances spread fairly evenly across bins for a circular view.
    // Bins partition the sort only. Every comparison still uses the full key.
    template <typename T> void SortTerrainDistances(std::vector<T>& visible, std::vector<T>& scratch) {
        const auto nearer = [](const T& a, const T& b) {
            return a.distance < b.distance;
        };
        const size_t count = visible.size();
        if (count < 768 || count > UINT32_MAX - 16u) {
            std::sort(visible.begin(), visible.end(), nearer);
            return;
        }
        const float furthest = std::max_element(visible.begin(), visible.end(), nearer)->distance;
        if (!(furthest >= 1.0f) || !std::isfinite(furthest)) {
            std::sort(visible.begin(), visible.end(), nearer);
            return;
        }
        // Grow the histogram with view distance. Small views retain the
        // small working set, large ones avoid thousands of comparison sorts.
        const size_t bins = count >= 8192 ? 4096 : count >= 4096 ? 2048 : 512;
        std::array<uint32_t, 4096> offsets;
        const auto ends = std::span(offsets).first(bins);
        std::ranges::fill(ends, 0u);
        const float scale = float(bins - 1) / furthest;
        const auto bin = [&](const T& item) {
            return std::min(bins - 1, static_cast<size_t>(std::max(0.f, item.distance * scale)));
        };
        for (const auto& item : visible)
            ++ends[bin(item)];
        uint32_t start = 0;
        for (auto& offset : ends) {
            const uint32_t length = offset;
            offset = start;
            start += length;
        }
        // Keep the other allocation alive between camera movements. Every bin
        // writes its full range, so a stable count needs no initialization or copy back.
        scratch.resize(count);
        for (const auto& item : visible)
            scratch[ends[bin(item)]++] = item;
        visible.swap(scratch);
        start = 0;
        for (uint32_t end : ends) {
            if (end > start + 16) {
                std::sort(visible.data() + start, visible.data() + end, nearer);
            } else {
                // Most bins fit in a handful of cache lines. Avoid a general
                // sort and move only the entries that are out of order.
                for (size_t i = start + 1; i < end; ++i) {
                    if (!nearer(visible[i], visible[i - 1]))
                        continue;
                    const T item = visible[i];
                    size_t j = i;
                    do {
                        visible[j] = visible[j - 1];
                        --j;
                    } while (j > start && nearer(item, visible[j - 1]));
                    visible[j] = item;
                }
            }
            start = end;
        }
    }
}
