#pragma once

#include <algorithm>

namespace perlin::gpu {
    // Half-open cell coordinates. A new texture needs a full initialization.
    // Subsequent uploads must erase the last visible actors, even after an
    // arbitrary number of frames without a velocity field.
    struct VelocityRegion {
        int left, top, right, bottom;

        void Include(VelocityRegion other) {
            left = std::min(left, other.left);
            top = std::min(top, other.top);
            right = std::max(right, other.right);
            bottom = std::max(bottom, other.bottom);
        }

        template <typename Cell>
        void Clear(Cell* cells, int pitch) const {
            for (int y = top; y < bottom; ++y)
                std::fill_n(cells + y * pitch + left, right - left, Cell{});
        }
    };
}
