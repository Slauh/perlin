#pragma once
#include "render/UiPrimitives.hpp"

#include <algorithm>
#include <cstring>
#include <memory>
#include <vector>

namespace perlin::gpu {
    // A shader pack may still own the previous mesh. Otherwise update the CPU
    // mirror in place, using the same changed interval as the GPU upload.
    template <class T>
    void UpdateUiMirror(std::shared_ptr<std::vector<T>>& mirror, const T* next, size_t first, size_t end) {
        if (mirror.use_count() == 1)
            std::copy(next + first, next + end, mirror->begin() + first);
        else
            mirror = std::make_shared<std::vector<T>>(next, next + mirror->size());
    }

    inline bool UiPositionsChanged(const UiVertex* before, const UiVertex* after, size_t first, size_t end) {
        for (size_t i = first; i < end; ++i)
            if (std::memcmp(before + i, after + i, 3 * sizeof(float)))
                return true;
        return false;
    }
}
