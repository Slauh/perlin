#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace perlin::gpu {
    // Squared distances spread fairly evenly across bins for a circular view.
    // Bins partition the sort only. Every comparison still uses the full key.
    template <typename T> void SortTerrainDistances(std::vector<T>& visible, std::vector<T>& scratch) {
        const auto nearer = [](const T& a, const T& b) {
            return a.distance < b.distance;
        };
        const size_t count = visible.size();
        if (count < 768) {
            std::sort(visible.begin(), visible.end(), nearer);
            return;
        }
        const float furthest = std::max_element(visible.begin(), visible.end(), nearer)->distance;
        if (!(furthest >= 1.0f) || !std::isfinite(furthest)) {
            std::sort(visible.begin(), visible.end(), nearer);
            return;
        }
        constexpr size_t bins = 512;
        std::array<size_t, bins> ends{};
        const float scale = float(bins - 1) / furthest;
        const auto bin = [&](const T& item) {
            return std::min(bins - 1, static_cast<size_t>(std::max(0.f, item.distance * scale)));
        };
        for (const auto& item : visible)
            ++ends[bin(item)];
        size_t start = 0;
        for (auto& offset : ends) {
            const size_t length = offset;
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
        for (size_t end : ends) {
            if (end > start + 1)
                std::sort(visible.data() + start, visible.data() + end, nearer);
            start = end;
        }
    }
}
